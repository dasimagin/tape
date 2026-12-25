#pragma once

#include "core/src/common.h"
#include "core/src/header.h"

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

// All chunks of one recording in write order.
typedef struct {
  tape_uuid uuid;
  tape_chunk_descriptor* chunks;
  size_t chunk_count;
} tape_index;

static inline void tape_index_free(tape_index* const index) {
  free(index->chunks);
  *index = (tape_index){};
}
