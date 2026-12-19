#pragma once

#include <tape/cpp/common.h>
#include <tape/query.h>

#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace tape {

namespace detail {

struct Snapshot;

} // namespace detail

struct QueryOptions {
  std::optional<std::span<const tape_topic_id>> topics = std::nullopt;
  tape_timeline timeline = TAPE_PUBLISH_TIME;
  tape_time_range time = {0, UINT64_MAX};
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

} // namespace tape
