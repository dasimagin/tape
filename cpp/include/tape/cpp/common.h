#pragma once

#include <tape/common.h>

#include <expected>
#include <span>

namespace tape {

template <class T> using Result = std::expected<T, tape_status>;
using Bytes = std::span<const uint8_t>;

struct Message {
  tape_topic_id topic_id;
  uint64_t publish_ts;
  uint64_t source_ts;
  Bytes payload;
};

namespace detail {

inline Result<void> check(tape_status status) {
  if (status != TAPE_OK) {
    return std::unexpected(status);
  }
  return {};
}

} // namespace detail

} // namespace tape
