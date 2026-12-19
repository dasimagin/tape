#pragma once

#include <tape/common.h>
#include <tape/core/reader.h>
#include <tape/io.h>
#include <tape/meta.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace tape {

namespace detail {

struct Snapshot {
  Mapping meta, index, data;
  tape_reader *reader = nullptr;
  ~Snapshot() { tape_reader_close(reader); }
};

} // namespace detail

struct QueryOptions {
  std::optional<std::span<const TopicId>> topics = std::nullopt;
  Timeline timeline = Timeline::Publish;
  TimeRange time = {0, UINT64_MAX};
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
    TopicId topic;
    tape_message msg;
    auto status = tape_query_next(cursor.get(), &topic, &msg);
    if (status == TAPE_EOF) {
      return std::nullopt;
    }
    if (status != TAPE_OK) {
      return std::unexpected(static_cast<Status>(status));
    }
    return Message{topic, msg.publish_ts, msg.source_ts, {msg.payload.data, msg.payload.size}};
  }
};

class Reader {
  std::shared_ptr<detail::Snapshot> snapshot;
  explicit Reader(std::shared_ptr<detail::Snapshot> s) : snapshot(std::move(s)) {}

public:
  [[nodiscard]] static Result<Reader> open(
      const std::filesystem::path &path,
      size_t max_body_size = 256 << 20) {
    auto s = std::make_shared<detail::Snapshot>();
    if (auto result = s->index.open(path / "index"); !result) {
      return std::unexpected(result.error());
    }
    if (auto result = s->meta.open(path / "meta"); !result) {
      return std::unexpected(result.error());
    }
    if (auto result = s->data.open(path / "data"); !result) {
      return std::unexpected(result.error());
    }
    auto status =
        tape_reader_open(s->meta.bytes, s->index.bytes, s->data.bytes, max_body_size, &s->reader);
    if (status != TAPE_OK) {
      return std::unexpected(static_cast<Status>(status));
    }
    return Reader(std::move(s));
  }

  [[nodiscard]] bool finished() const { return tape_reader_finished(snapshot->reader); }

  [[nodiscard]] Uuid uuid() const { return tape_reader_uuid(snapshot->reader); }

  [[nodiscard]] std::span<const TopicDescriptor> topics() const {
    auto view = tape_reader_topics(snapshot->reader);
    return {view.data, view.size};
  }

  [[nodiscard]] std::span<const TypeDescriptor> types() const {
    auto view = tape_reader_types(snapshot->reader);
    return {view.data, view.size};
  }

  [[nodiscard]] Result<Query> query(QueryOptions options = {}) const {
    const TopicId empty = 0;
    const auto topics = options.topics.value_or(std::span<const TopicId>{});
    const auto *ids = options.topics && topics.empty() ? &empty : topics.data();
    tape_query *cursor;
    auto status = tape_reader_query(
        snapshot->reader,
        ids,
        topics.size(),
        static_cast<tape_timeline>(options.timeline),
        options.time,
        &cursor);
    if (status != TAPE_OK) {
      return std::unexpected(static_cast<Status>(status));
    }
    return Query(snapshot, cursor);
  }
};

} // namespace tape
