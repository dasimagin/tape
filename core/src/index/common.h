#pragma once

#include "core/src/header.h"
#include <tape/core/uuid.h>

#include <stdlib.h>

constexpr uint8_t INDEX_MAGIC[] = u8"\x89TAPE_INDX\r\n";

static_assert(sizeof(INDEX_MAGIC) == MAGIC_SIZE + 1);

// One chunk in data, stored in the index as is.
// The offset is absolute and time bounds are inclusive.
typedef struct [[gnu::packed]] {
  tape_topic_id topic_id;
  uint64_t offset;
  uint64_t length; // includes the chunk header
  tape_time_range publish;
  tape_time_range source;
  uint64_t message_count;
} tape_chunk_descriptor;

static_assert(sizeof(tape_chunk_descriptor) == 60);

// Chunks of one topic in time order.
typedef struct {
  tape_chunk_descriptor* chunks;
  size_t count;
} tape_topic_chunks;

// All chunks of one recording, grouped by topic.
typedef struct {
  tape_uuid uuid;
  tape_topic_chunks* topics; // indexed by topic ID
  size_t topic_count;
} tape_index;

static inline void tape_index_free(tape_index* const index) {
  for (size_t i = 0; i < index->topic_count; ++i) {
    free(index->topics[i].chunks);
  }
  free(index->topics);
  *index = (tape_index){};
}
