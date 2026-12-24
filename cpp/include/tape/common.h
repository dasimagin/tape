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
  Corrupted = TAPE_CORRUPTED,
  TooLarge = TAPE_TOO_LARGE,
  NoMemory = TAPE_NO_MEMORY,
  IoError = TAPE_IO_ERROR,
  Eof = TAPE_EOF,
  AlreadyExists = TAPE_ALREADY_EXISTS,
  Unsupported = TAPE_UNSUPPORTED,
};

template <class T> using Result = std::expected<T, Status>;
using Bytes = std::span<const uint8_t>;

struct Message {
  TopicId topic_id;
  Timestamp publish_ts;
  Timestamp source_ts;
  Bytes payload;
};

} // namespace tape
