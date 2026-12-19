#pragma once

#include <tape/cpp/io.h>
#include <tape/cpp/meta.h>
#include <tape/cpp/query.h>
#include <tape/reader.h>

#include <filesystem>
#include <memory>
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
