#pragma once

#include <tape/core/common.h>
#include <tape/core/uuid.h>

#include <expected>
#include <span>

namespace tape {

using TopicId = tape_topic_id;
using Uuid = tape_uuid;
using Timestamp = tape_timestamp; // nanoseconds
using TimeRange = tape_time_range;

enum class Timeline {
  Publish = TAPE_PUBLISH_TIME,
  Source = TAPE_SOURCE_TIME,
};

enum class Status {
  Ok = TAPE_OK,
  Invalid = TAPE_INVALID,
  Truncated = TAPE_TRUNCATED,
  NoSpace = TAPE_NO_SPACE,
  Overflow = TAPE_OVERFLOW,
  NoMemory = TAPE_NO_MEMORY,
  IoError = TAPE_IO_ERROR,
  Eof = TAPE_EOF,
  Stop = TAPE_STOP,
  AlreadyExists = TAPE_ALREADY_EXISTS,
};

template <class T> using Result = std::expected<T, Status>;
using Bytes = std::span<const uint8_t>;

struct Message {
  TopicId topic_id;
  Timestamp publish_ts;
  Timestamp source_ts;
  Bytes payload;
};

namespace detail {

inline Result<void> check(tape_status status) {
  if (status != TAPE_OK) {
    return std::unexpected(static_cast<Status>(status));
  }
  return {};
}

} // namespace detail

} // namespace tape
