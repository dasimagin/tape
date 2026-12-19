#pragma once

#include <tape/tape.h>

#include <cstdio>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tape {

template <class T> using Result = std::expected<T, tape_status>;
using Bytes = std::span<const uint8_t>;

struct Message {
  tape_topic_id topic_id;
  uint64_t publish_ts;
  uint64_t source_ts;
  Bytes payload;
};

struct QueryOptions {
  std::optional<std::span<const tape_topic_id>> topics = std::nullopt;
  tape_timeline timeline = TAPE_PUBLISH_TIME;
  tape_time_range time = {0, UINT64_MAX};
};

namespace detail {

inline tape_string_view view(std::string_view s) {
  return {s.data(), s.size()};
}

inline Result<void> check(tape_status status) {
  if (status != TAPE_OK) {
    return std::unexpected(status);
  }
  return {};
}

inline tape_sink sink(std::FILE *file) {
  return {file,
          [](void *ctx, const uint8_t *data, size_t size) {
            return std::fwrite(data, 1, size, static_cast<std::FILE *>(ctx));
          },
          [](void *ctx) {
            return std::fflush(static_cast<std::FILE *>(ctx)) == 0;
          }};
}

struct Mapping {
  tape_bytes_view bytes{};

  Mapping() = default;
  Mapping(const Mapping &) = delete;
  Mapping &operator=(const Mapping &) = delete;

  ~Mapping() {
    if (bytes.size) {
      munmap(const_cast<uint8_t *>(bytes.data), bytes.size);
    }
  }

  Result<void> open(const std::filesystem::path &path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
      return std::unexpected(TAPE_IO_ERROR);
    }
    struct stat info{};
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
      ::close(fd);
      return std::unexpected(TAPE_IO_ERROR);
    }
    if (info.st_size < static_cast<off_t>(sizeof(tape_uuid))) {
      ::close(fd);
      return std::unexpected(TAPE_TRUNCATED);
    }
    const auto size = static_cast<size_t>(info.st_size);
    void *p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (p == MAP_FAILED) {
      return std::unexpected(TAPE_IO_ERROR);
    }
    bytes = {static_cast<const uint8_t *>(p), size};
    return {};
  }
};

struct Snapshot {
  Mapping meta, index, data;
  tape_reader *reader = nullptr;
  ~Snapshot() { tape_reader_close(reader); }
};

} // namespace detail

class Writer {
  struct State {
    std::FILE *meta = nullptr, *index = nullptr, *data = nullptr;
    tape_writer *writer = nullptr;

    tape_status close() {
      auto status = writer ? tape_writer_close(writer) : TAPE_OK;
      writer = nullptr;
      for (auto file : {meta, index, data}) {
        if (file && std::fclose(file) && status == TAPE_OK) {
          status = TAPE_IO_ERROR;
        }
      }
      meta = index = data = nullptr;
      return status;
    }

    ~State() { close(); }
  };

  std::unique_ptr<State> state;
  explicit Writer(std::unique_ptr<State> s) : state(std::move(s)) {}

public:
  [[nodiscard]] static Result<Writer>
  create(const std::filesystem::path &path,
         tape_writer_options options = {{1 << 20, 0, 0}, {0, 256, 0}}) {
    if (!options.chunk.bytes) {
      return std::unexpected(TAPE_INVALID);
    }
    tape_uuid uuid;
    auto status = tape_uuid_generate(&uuid);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    std::error_code ec;
    if (!std::filesystem::create_directory(path, ec)) {
      return std::unexpected(ec ? TAPE_IO_ERROR : TAPE_ALREADY_EXISTS);
    }
    auto s = std::make_unique<State>();
    s->meta = std::fopen((path / "meta").c_str(), "wbx");
    s->index = std::fopen((path / "index").c_str(), "wbx");
    s->data = std::fopen((path / "data").c_str(), "wbx");
    if (!s->meta || !s->index || !s->data) {
      return std::unexpected(TAPE_IO_ERROR);
    }
    status =
        tape_writer_open(uuid, detail::sink(s->meta), detail::sink(s->index),
                         detail::sink(s->data), options, &s->writer);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return Writer(std::move(s));
  }

  [[nodiscard]] Result<tape_type_id> add_type(std::string_view name,
                                              std::string_view encoding = "raw",
                                              Bytes schema = {}) {
    tape_type_id id;
    auto status = tape_writer_add_type(state->writer, detail::view(name),
                                       detail::view(encoding),
                                       {schema.data(), schema.size()}, &id);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return id;
  }

  [[nodiscard]] Result<tape_topic_id>
  add_topic(std::string_view name, tape_type_id type,
            tape_compression compression = TAPE_COMPRESSION_NONE) {
    tape_topic_id id;
    auto status = tape_writer_add_topic(state->writer, detail::view(name), type,
                                        compression, &id);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return id;
  }

  [[nodiscard]] Result<void> write(tape_topic_id topic, Bytes payload,
                                   uint64_t publish_ts,
                                   std::optional<uint64_t> source_ts = {}) {
    return detail::check(tape_writer_write(state->writer, topic,
                                           {publish_ts,
                                            source_ts.value_or(publish_ts),
                                            {payload.data(), payload.size()}}));
  }

  [[nodiscard]] Result<void> flush() {
    return detail::check(tape_writer_flush(state->writer));
  }

  [[nodiscard]] Result<void> close() { return detail::check(state->close()); }
};

class Query {
  friend class Reader;
  std::shared_ptr<detail::Snapshot> snapshot;
  std::unique_ptr<tape_query, decltype(&tape_query_close)> cursor;

  Query(std::shared_ptr<detail::Snapshot> s, tape_query *q)
      : snapshot(std::move(s)), cursor(q, tape_query_close) {}

public:
  // A message borrows its payload until the next call or query destruction.
  [[nodiscard]] Result<std::optional<Message>> next() {
    tape_topic_id topic;
    tape_message msg;
    auto status = tape_query_next(cursor.get(), &topic, &msg);
    if (status == TAPE_EOF) {
      return std::nullopt;
    }
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return Message{topic,
                   msg.publish_ts,
                   msg.source_ts,
                   {msg.payload.data, msg.payload.size}};
  }
};

class Reader {
  std::shared_ptr<detail::Snapshot> snapshot;
  explicit Reader(std::shared_ptr<detail::Snapshot> s)
      : snapshot(std::move(s)) {}

public:
  [[nodiscard]] static Result<Reader> open(const std::filesystem::path &path,
                                           size_t max_body_size = 256 << 20) {
    auto s = std::make_shared<detail::Snapshot>();
    // Map the index first so all referenced chunks are visible.
    if (auto result = s->index.open(path / "index"); !result) {
      return std::unexpected(result.error());
    }
    if (auto result = s->meta.open(path / "meta"); !result) {
      return std::unexpected(result.error());
    }
    if (auto result = s->data.open(path / "data"); !result) {
      return std::unexpected(result.error());
    }
    auto status = tape_reader_open(s->meta.bytes, s->index.bytes, s->data.bytes,
                                   max_body_size, &s->reader);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return Reader(std::move(s));
  }

  [[nodiscard]] bool finished() const {
    return tape_reader_finished(snapshot->reader);
  }

  [[nodiscard]] tape_uuid uuid() const {
    return tape_reader_uuid(snapshot->reader);
  }

  [[nodiscard]] std::span<const tape_topic_descriptor> topics() const {
    auto view = tape_reader_topics(snapshot->reader);
    return {view.data, view.size};
  }

  [[nodiscard]] std::span<const tape_type_descriptor> types() const {
    auto view = tape_reader_types(snapshot->reader);
    return {view.data, view.size};
  }

  [[nodiscard]] Result<Query> query(QueryOptions options = {}) const {
    // A null pointer selects all topics. An explicit empty span selects none.
    const tape_topic_id empty = 0;
    const auto topics =
        options.topics.value_or(std::span<const tape_topic_id>{});
    const auto *ids = options.topics && topics.empty() ? &empty : topics.data();
    tape_query *cursor;
    auto status = tape_reader_query(snapshot->reader, ids, topics.size(),
                                    options.timeline, options.time, &cursor);
    if (status != TAPE_OK) {
      return std::unexpected(status);
    }
    return Query(snapshot, cursor);
  }
};

} // namespace tape
