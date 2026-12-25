#pragma once

#include "core/src/header.h"
#include <tape/core/common.h>

constexpr uint8_t DATA_MAGIC[] = u8"\x89TAPE_DATA\r\n";

static_assert(sizeof(DATA_MAGIC) == MAGIC_SIZE + 1);

// Followed by the body. Both sizes are equal without compression.
typedef struct [[gnu::packed]] {
  uint32_t topic_id;
  uint64_t compressed_size;
  uint64_t uncompressed_size;
} data_chunk_header;

static_assert(sizeof(data_chunk_header) == 20);

// Followed by the payload.
typedef struct [[gnu::packed]] {
  uint64_t publish_ts;
  uint64_t source_ts;
  uint64_t size;
} data_message_header;

static_assert(sizeof(data_message_header) == 24);

static inline void include_time(tape_time_range* const range, const tape_timestamp stamp) {
  if (stamp < range->min) {
    range->min = stamp;
  }
  if (stamp > range->max) {
    range->max = stamp;
  }
}
