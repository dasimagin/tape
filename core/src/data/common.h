#pragma once

#include "core/src/header.h"
#include <tape/core/common.h>

// The first allocation for the messages of a topic.
constexpr size_t MIN_CHUNK_CAPACITY = 4096;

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
