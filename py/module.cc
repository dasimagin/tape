#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include <cstdio>
#include <memory>
#include <utility>

#include <tape/tape.h>

namespace nb = nanobind;

namespace {

void check(tape_status status) {
    switch (status) {
        case TAPE_OK: return;
        case TAPE_ALREADY_EXISTS: throw nb::value_error("Type already registered");
        case TAPE_STOP:
        case TAPE_EOF: throw nb::stop_iteration();
        case TAPE_TRUNCATED: throw nb::value_error("Truncated tape");
        case TAPE_INVALID: throw nb::value_error("Invalid tape or argument");
        case TAPE_NO_SPACE: throw nb::value_error("Chunk exceeds max_body_size");
        case TAPE_NO_MEMORY: throw std::bad_alloc();
        case TAPE_OVERFLOW: PyErr_SetString(PyExc_OverflowError, "Tape size overflow"); break;
        case TAPE_IO_ERROR: PyErr_SetString(PyExc_OSError, "Tape I/O failed"); break;
    }
    throw nb::python_error();
}

struct Buffer {
    Py_buffer view{};
    explicit Buffer(nb::handle object) {
        if (PyObject_GetBuffer(object.ptr(), &view, PyBUF_SIMPLE) < 0) throw nb::python_error();
    }
    Buffer(const Buffer &) = delete;
    ~Buffer() { PyBuffer_Release(&view); }
    tape_bytes_view bytes() const {
        return {static_cast<const uint8_t *>(view.buf), static_cast<size_t>(view.len)};
    }
};

using File = std::unique_ptr<FILE, decltype(&std::fclose)>;

File open_file(nb::bytes path) {
    FILE *file = std::fopen(path.c_str(), "wbx");
    if (!file) {
        PyErr_SetFromErrnoWithFilename(PyExc_OSError, path.c_str());
        throw nb::python_error();
    }
    return File(file, std::fclose);
}

tape_sink sink(FILE *file) {
    return {
        file,
        [](void *ctx, const uint8_t *p, size_t n) {
            return std::fwrite(p, 1, n, static_cast<FILE *>(ctx));
        },
        [](void *ctx) { return std::fflush(static_cast<FILE *>(ctx)) == 0; },
    };
}

struct Writer {
    File meta, index, data;
    tape_writer *writer = nullptr;

    Writer(nb::bytes m, nb::bytes i, nb::bytes d, size_t bytes,
           size_t messages, size_t segments)
        : meta(open_file(m)), index(open_file(i)), data(open_file(d)) {
        tape_uuid id;
        check(tape_uuid_generate(&id));
        check(tape_writer_open(id, sink(meta.get()), sink(index.get()), sink(data.get()),
                               {{bytes, messages, 0}, {0, segments, 0}}, &writer));
    }

    ~Writer() {
        if (writer) (void)tape_writer_close(writer);
    }

    uint32_t add(const std::string &name, const std::string &type,
                 const std::string &encoding, uint16_t compression, nb::bytes schema) {
        tape_type_id type_id;
        auto status = tape_writer_add_type(
            writer, {type.data(), type.size()}, {encoding.data(), encoding.size()},
            {reinterpret_cast<const uint8_t *>(schema.c_str()), schema.size()}, &type_id);
        if (status != TAPE_ALREADY_EXISTS) check(status);
        tape_topic_id id;
        check(tape_writer_add_topic(writer, {name.data(), name.size()}, type_id,
                                    static_cast<tape_compression>(compression), &id));
        return id;
    }

    void write(uint32_t id, nb::handle payload, uint64_t publish, uint64_t source) {
        Buffer input(payload);
        check(tape_writer_write(writer, id, {publish, source, input.bytes()}));
    }

    void close() {
        if (!writer) return;
        auto status = tape_writer_close(std::exchange(writer, nullptr));
        meta.reset();
        data.reset();
        index.reset();
        check(status);
    }
};

struct Query {
    tape_query *query = nullptr;
    ~Query() { tape_query_close(query); }

    nb::tuple next() {
        tape_topic_id id;
        tape_message message;
        tape_status status;
        {
            nb::gil_scoped_release release;
            status = tape_query_next(query, &id, &message);
        }
        check(status);
        return nb::make_tuple(id, message.publish_ts, message.source_ts,
                              nb::bytes(message.payload.data, message.payload.size));
    }
};

struct Reader {
    Buffer meta, index, data;
    tape_reader *reader = nullptr;

    Reader(nb::handle m, nb::handle i, nb::handle d, size_t limit)
        : meta(m), index(i), data(d) {
        tape_status status;
        {
            nb::gil_scoped_release release;
            status = tape_reader_open(meta.bytes(), index.bytes(), data.bytes(), limit, &reader);
        }
        check(status);
    }
    ~Reader() { tape_reader_close(reader); }

    Query *resume(const Query &previous) const {
        auto q = std::make_unique<Query>();
        check(tape_reader_resume(reader, previous.query, &q->query));
        return q.release();
    }

    nb::list topics() const {
        nb::list result;
        const auto topics = tape_reader_topics(reader);
        const auto types = tape_reader_types(reader);
        for (size_t i = 0; i < topics.size; ++i) {
            const auto &topic = topics.data[i];
            size_t j = 0;
            while (j < types.size && types.data[j].id != topic.type_id) ++j;
            if (j == types.size) throw nb::value_error("Missing message type");
            const auto &type = types.data[j];
            result.append(nb::make_tuple(
                topic.id, nb::str(topic.name.data, topic.name.size),
                nb::str(type.name.data, type.name.size), nb::str(type.encoding.data, type.encoding.size),
                static_cast<int>(topic.compression), nb::bytes(type.schema.data, type.schema.size)));
        }
        return result;
    }

    Query *read(const std::vector<uint32_t> &ids, bool all, uint64_t start,
                uint64_t end, int timeline) const {
        auto q = std::make_unique<Query>();
        uint32_t empty = 0;
        const auto *topics = all ? nullptr : ids.empty() ? &empty : ids.data();
        check(tape_reader_query(reader, topics, ids.size(), static_cast<tape_timeline>(timeline),
                                {start, end}, &q->query));
        return q.release();
    }
};

}  // namespace

NB_MODULE(_native, m) {
    nb::class_<Writer>(m, "Writer")
        .def(nb::init<nb::bytes, nb::bytes, nb::bytes, size_t, size_t, size_t>())
        .def("add", &Writer::add)
        .def("write", &Writer::write)
        .def("flush", [](Writer &w) { check(tape_writer_flush(w.writer)); })
        .def("close", &Writer::close);
    nb::class_<Query>(m, "Query").def("__next__", &Query::next);
    nb::class_<Reader>(m, "Reader")
        .def(nb::init<nb::handle, nb::handle, nb::handle, size_t>())
        .def_prop_ro("finished", [](const Reader &r) { return tape_reader_finished(r.reader); })
        .def("topics", &Reader::topics)
        .def("resume", &Reader::resume, nb::rv_policy::take_ownership, nb::keep_alive<0, 1>())
        .def("read", &Reader::read, nb::rv_policy::take_ownership, nb::keep_alive<0, 1>());
}
