#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>

#include <tape/core.h>

namespace nb = nanobind;

namespace {

void check(const tape_status status) {
  switch (status) {
  case TAPE_OK:
    return;
  case TAPE_ALREADY_EXISTS:
    throw nb::value_error("Topic already registered");
  case TAPE_EOF:
    throw nb::stop_iteration();
  case TAPE_CORRUPTED:
    throw nb::value_error("Corrupted tape");
  case TAPE_INVALID:
    throw nb::value_error("Invalid argument");
  case TAPE_TOO_LARGE:
    throw nb::value_error("Chunk exceeds max_body_size");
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

  tape_input input() const {
    return {
        view.buf,
        [](void* const context, const uint64_t offset, uint8_t* const data, const size_t size) -> tape_ssize {
          std::memcpy(data, static_cast<const uint8_t*>(context) + offset, size);
          return static_cast<tape_ssize>(size);
        },
        static_cast<uint64_t>(view.len),
    };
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
      const size_t bytes,
      const size_t messages,
      const size_t segments)
      : meta(openFile(m)), index(openFile(i)), data(openFile(d)) {
    tape_uuid id;
    check(tape_uuid_generate(&id));
    const tape_sink sink{fileStream(meta.get()), fileStream(index.get()), fileStream(data.get())};
    const tape_writer_options options{{bytes, messages, 0}, {0, segments, 0}};
    check(tape_writer_open(id, &sink, &options, &writer));
  }

  ~Writer() {
    if (writer) {
      (void)tape_writer_close(writer);
    }
  }

  uint32_t add(
      const std::string& name,
      const std::string& type,
      const std::string& encoding,
      const uint16_t compression,
      const nb::bytes schema) {
    tape_type_id type_id;
    const auto status = tape_writer_add_type(
        writer,
        {type.data(), type.size()},
        {encoding.data(), encoding.size()},
        {reinterpret_cast<const uint8_t*>(schema.c_str()), schema.size()},
        &type_id);
    if (status != TAPE_ALREADY_EXISTS) {
      check(status);
    }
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

  void flush() const {
    check(tape_writer_flush(writer));
    for (FILE* const file : {data.get(), meta.get(), index.get()}) {
      if (std::fflush(file)) {
        check(TAPE_IO_ERROR);
      }
    }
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
  tape_query* query = nullptr;
  ~Query() { tape_query_close(query); }

  nb::tuple next() {
    tape_message message;
    tape_status status;
    {
      const nb::gil_scoped_release release;
      status = tape_query_next(query, &message);
    }
    check(status);
    return nb::make_tuple(
        message.topic_id,
        message.publish_ts,
        message.source_ts,
        nb::bytes(message.payload.data, message.payload.size));
  }
};

struct Reader {
  Buffer meta, index, data;
  tape_reader* reader = nullptr;

  Reader(const nb::handle m, const nb::handle i, const nb::handle d, const size_t limit)
      : meta(m), index(i), data(d) {
    tape_status status;
    {
      const nb::gil_scoped_release release;
      const tape_source source{meta.input(), index.input(), data.input()};
      const tape_reader_options options{limit};
      status = tape_reader_open(&source, &options, &reader);
    }
    check(status);
  }
  ~Reader() { tape_reader_close(reader); }

  nb::list topics() const {
    nb::list result;
    const auto topics = tape_reader_topics(reader);
    const auto types = tape_reader_types(reader);
    for (size_t i = 0; i < topics.size; ++i) {
      const auto& topic = topics.data[i];
      size_t j = 0;
      while (j < types.size && types.data[j].id != topic.type_id) {
        ++j;
      }
      if (j == types.size) {
        throw nb::value_error("Missing message type");
      }
      const auto& type = types.data[j];
      result.append(
          nb::make_tuple(
              topic.id,
              nb::str(topic.name.data, topic.name.size),
              nb::str(type.name.data, type.name.size),
              nb::str(type.encoding.data, type.encoding.size),
              static_cast<int>(topic.compression),
              nb::bytes(type.schema.data, type.schema.size)));
    }
    return result;
  }

  Query* read(
      const std::vector<uint32_t>& ids,
      const bool all,
      const uint64_t start,
      const uint64_t end,
      const int timeline) const {
    auto q = std::make_unique<Query>();
    const uint32_t empty = 0;
    const auto* const topics = all ? nullptr : ids.empty() ? &empty : ids.data();
    check(tape_reader_query(
        reader,
        topics,
        ids.size(),
        static_cast<tape_timeline>(timeline),
        {start, end},
        &q->query));
    return q.release();
  }
};

} // namespace

NB_MODULE(_native, m) {
  nb::class_<Writer>(m, "Writer")
      .def(nb::init<nb::bytes, nb::bytes, nb::bytes, size_t, size_t, size_t>())
      .def("add", &Writer::add)
      .def("write", &Writer::write)
      .def("flush", &Writer::flush)
      .def("close", &Writer::close);
  nb::class_<Query>(m, "Query").def("__next__", &Query::next);
  nb::class_<Reader>(m, "Reader")
      .def(nb::init<nb::handle, nb::handle, nb::handle, size_t>())
      .def("topics", &Reader::topics)
      .def("read", &Reader::read, nb::rv_policy::take_ownership, nb::keep_alive<0, 1>());
}
