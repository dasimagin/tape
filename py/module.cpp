#include <nanobind/nanobind.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>

#include <tape/core.h>

namespace nb = nanobind;

namespace {

void check(const tape_status status) {
  switch (status) {
  case TAPE_OK:
    return;
  case TAPE_ALREADY_EXISTS:
    throw nb::value_error("Name already registered");
  case TAPE_EOF:
    throw nb::stop_iteration();
  case TAPE_CORRUPTED:
    throw nb::value_error("Corrupted tape");
  case TAPE_UNSUPPORTED:
    throw nb::value_error("Unsupported format version");
  case TAPE_NEED_CHUNK: // Query adds the chunks itself
  case TAPE_INVALID:
    throw nb::value_error("Invalid argument");
  case TAPE_TOO_LARGE:
    throw nb::value_error("Chunk exceeds max_chunk_bytes");
  case TAPE_NO_MEMORY:
    throw std::bad_alloc();
  case TAPE_IO_ERROR:
    PyErr_SetString(PyExc_OSError, "Tape I/O failed");
    break;
  }
  throw nb::python_error();
}

struct Buffer {
  Py_buffer view{};
  explicit Buffer(const nb::handle object) {
    if (PyObject_GetBuffer(object.ptr(), &view, PyBUF_SIMPLE) < 0) {
      throw nb::python_error();
    }
  }
  Buffer(const Buffer&) = delete;
  ~Buffer() { PyBuffer_Release(&view); }
  tape_bytes_view bytes() const {
    return {static_cast<const uint8_t*>(view.buf), static_cast<size_t>(view.len)};
  }
};

using File = std::unique_ptr<FILE, decltype(&std::fclose)>;

File openFile(const nb::bytes path) {
  FILE* const file = std::fopen(path.c_str(), "wbx");
  if (!file) {
    PyErr_SetFromErrnoWithFilename(PyExc_OSError, path.c_str());
    throw nb::python_error();
  }
  return File(file, std::fclose);
}

tape_output fileStream(FILE* const file) {
  return {
      file,
      [](void* const ctx, const uint8_t* const p, const size_t n) -> tape_ssize {
        return static_cast<tape_ssize>(std::fwrite(p, 1, n, static_cast<FILE*>(ctx)));
      },
  };
}

struct Writer {
  File meta, index, data;
  tape_writer* writer = nullptr;

  Writer(
      const nb::bytes m,
      const nb::bytes i,
      const nb::bytes d,
      const std::optional<nb::bytes>& uuid,
      const size_t chunk_bytes,
      const size_t chunk_messages,
      const uint64_t chunk_duration_ns)
      : meta(openFile(m)), index(openFile(i)), data(openFile(d)) {
    tape_uuid id;
    if (uuid) {
      std::memcpy(id.bytes, uuid->c_str(), sizeof(id.bytes));
    } else {
      check(tape_uuid_generate(&id));
    }
    const tape_sink sink{fileStream(meta.get()), fileStream(index.get()), fileStream(data.get())};
    const tape_writer_options options{chunk_bytes, chunk_messages, chunk_duration_ns};
    check(tape_writer_open(id, &sink, &options, &writer));
  }

  ~Writer() {
    if (writer) {
      (void)tape_writer_close(writer);
    }
  }

  uint32_t addType(
      const std::string& name,
      const std::string& encoding,
      const nb::bytes schema) {
    tape_type_id id;
    check(tape_writer_add_type(
        writer,
        {name.data(), name.size()},
        {encoding.data(), encoding.size()},
        {reinterpret_cast<const uint8_t*>(schema.c_str()), schema.size()},
        &id));
    return id;
  }

  uint32_t addTopic(const std::string& name, const uint32_t type_id, const uint16_t compression) {
    tape_topic_id id;
    check(tape_writer_add_topic(
        writer,
        {name.data(), name.size()},
        type_id,
        static_cast<tape_compression>(compression),
        &id));
    return id;
  }

  void write(
      const uint32_t id,
      const nb::handle payload,
      const uint64_t publish,
      const uint64_t source) {
    const Buffer input(payload);
    const tape_message message{id, publish, source, input.bytes()};
    check(tape_writer_write(writer, &message));
  }

  void close() {
    if (!writer) {
      return;
    }
    auto status = tape_writer_close(std::exchange(writer, nullptr));
    for (File* const file : {&data, &meta, &index}) {
      if (std::fclose(file->release()) && status == TAPE_OK) {
        status = TAPE_IO_ERROR;
      }
    }
    check(status);
  }
};

struct Query {
  tape_bytes_view data; // contents of the file, the reader keeps them
  tape_query* query = nullptr;

  explicit Query(const tape_bytes_view data) : data(data) {}
  ~Query() { tape_query_close(query); }

  nb::tuple next() {
    tape_message message;
    tape_byte_range needed;
    auto status = tape_query_next(query, &message, &needed);
    while (status == TAPE_NEED_CHUNK) {
      if (needed.offset > data.size || needed.size > data.size - needed.offset) {
        check(TAPE_CORRUPTED);
      }
      check(tape_query_add_chunk(query, {data.data + needed.offset, needed.size}));
      status = tape_query_next(query, &message, &needed);
    }
    check(status);
    return nb::make_tuple(
        message.topic_id,
        message.publish_ts,
        message.source_ts,
        nb::bytes(message.payload.data, message.payload.size));
  }
};

tape_header readHeader(const Buffer& file, const tape_file_type type) {
  tape_header header;
  check(tape_header_read(file.bytes(), &header));
  if (header.type != type) {
    check(TAPE_CORRUPTED);
  }
  return header;
}

// Get the contents after the header. Read the header first.
tape_bytes_view getContents(const Buffer& file) {
  const auto bytes = file.bytes();
  return {bytes.data + TAPE_HEADER_SIZE, bytes.size - TAPE_HEADER_SIZE};
}

template <auto close> struct Closer {
  template <class T> void operator()(T* const handle) const { close(handle); }
};

struct Reader {
  Buffer meta_file, index_file, data_file;
  size_t max_chunk_bytes;
  tape_uuid id{};
  std::unique_ptr<tape_meta_reader, Closer<tape_meta_reader_close>> meta;
  std::unique_ptr<tape_index_reader, Closer<tape_index_reader_close>> index;
  std::unique_ptr<tape_chunk_cache, Closer<tape_chunk_cache_close>> cache;

  Reader(
      const nb::handle m,
      const nb::handle i,
      const nb::handle d,
      const size_t max_chunk_bytes,
      const size_t max_cache_bytes)
      : meta_file(m), index_file(i), data_file(d), max_chunk_bytes(max_chunk_bytes) {
    const auto header = readHeader(meta_file, TAPE_FILE_META);
    if (!tape_header_match(header, readHeader(index_file, TAPE_FILE_INDEX)) ||
        !tape_header_match(header, readHeader(data_file, TAPE_FILE_DATA))) {
      check(TAPE_CORRUPTED);
    }
    id = header.uuid;

    tape_meta_reader* meta_reader;
    check(tape_meta_reader_open(&meta_reader));
    meta.reset(meta_reader);
    check(tape_meta_reader_push(meta_reader, getContents(meta_file)));
    check(tape_meta_reader_finish(meta_reader));

    tape_index_reader* index_reader;
    check(tape_index_reader_open(tape_meta_reader_topics(meta_reader).size, &index_reader));
    index.reset(index_reader);
    check(tape_index_reader_push(index_reader, getContents(index_file)));
    check(tape_index_reader_finish(index_reader));

    tape_chunk_cache* chunk_cache;
    check(tape_chunk_cache_open(max_cache_bytes, &chunk_cache));
    cache.reset(chunk_cache);
  }

  nb::bytes uuid() const { return nb::bytes(id.bytes, sizeof(id.bytes)); }

  nb::list types() const {
    nb::list result;
    const auto types = tape_meta_reader_types(meta.get());
    for (size_t i = 0; i < types.size; ++i) {
      const auto& type = types.data[i];
      result.append(
          nb::make_tuple(
              type.id,
              nb::str(type.name.data, type.name.size),
              nb::str(type.encoding.data, type.encoding.size),
              nb::bytes(type.schema.data, type.schema.size)));
    }
    return result;
  }

  nb::list topics() const {
    nb::list result;
    const auto topics = tape_meta_reader_topics(meta.get());
    for (size_t i = 0; i < topics.size; ++i) {
      const auto& topic = topics.data[i];
      result.append(
          nb::make_tuple(
              topic.id,
              nb::str(topic.name.data, topic.name.size),
              topic.type_id,
              static_cast<int>(topic.compression)));
    }
    return result;
  }

  // An empty list selects all topics.
  nb::tuple stats(const std::vector<uint32_t>& topics) const {
    tape_stats stats;
    check(tape_index_reader_stats(index.get(), topics.data(), topics.size(), &stats));
    return nb::make_tuple(
        stats.publish.min,
        stats.publish.max,
        stats.source.min,
        stats.source.max,
        stats.message_count);
  }

  Query* query(
      const std::vector<uint32_t>& topics,
      const int timeline,
      const uint64_t min,
      const uint64_t max,
      const bool include_previous) const {
    auto q = std::make_unique<Query>(data_file.bytes());
    const tape_query_options options{
        topics.data(),
        topics.size(),
        static_cast<tape_timeline>(timeline),
        {min, max},
        include_previous,
        max_chunk_bytes,
    };
    check(tape_query_open(meta.get(), index.get(), cache.get(), &options, &q->query));
    return q.release();
  }
};

} // namespace

NB_MODULE(_native, m) {
  nb::class_<Writer>(m, "Writer")
      .def(
          nb::init<
              nb::bytes,
              nb::bytes,
              nb::bytes,
              std::optional<nb::bytes>,
              size_t,
              size_t,
              uint64_t>())
      .def("add_type", &Writer::addType)
      .def("add_topic", &Writer::addTopic)
      .def("write", &Writer::write)
      .def("close", &Writer::close);
  nb::class_<Query>(m, "Query").def("__next__", &Query::next);
  nb::class_<Reader>(m, "Reader")
      .def(nb::init<nb::handle, nb::handle, nb::handle, size_t, size_t>())
      .def("uuid", &Reader::uuid)
      .def("types", &Reader::types)
      .def("topics", &Reader::topics)
      .def("stats", &Reader::stats)
      .def("query", &Reader::query, nb::rv_policy::take_ownership, nb::keep_alive<0, 1>());
}
