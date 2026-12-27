#pragma once

#include "core/src/header.h"
#include <tape/core/uuid.h>

#include <stdlib.h>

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

constexpr size_t CHUNK_DESCRIPTOR_SIZE = sizeof(tape_chunk_descriptor);

static_assert(CHUNK_DESCRIPTOR_SIZE == 60);

static inline void extend_range(tape_time_range* const range, const tape_timestamp stamp) {
  if (stamp < range->min) {
    range->min = stamp;
  }
  if (stamp > range->max) {
    range->max = stamp;
  }
}

// Chunks of one topic in time order.
typedef struct {
  tape_chunk_descriptor* chunks;
  size_t count;
  size_t capacity; // chunks allocated
} tape_topic_chunks;

// All chunks of one recording, grouped by topic.
typedef struct {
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

static inline bool valid_topics(
    const tape_index* const index,
    const tape_topic_id* const topics,
    const size_t count) {
  if (!topics && count) {
    return false;
  }
  for (size_t i = 0; i < count; ++i) {
    if (topics[i] >= index->topic_count) {
      return false;
    }
  }
  return true;
}

// An empty list has all topics.
static inline bool has_topic(
    const tape_topic_id* const topics,
    const size_t count,
    const tape_topic_id topic) {
  if (!count) {
    return true;
  }
  for (size_t i = 0; i < count; ++i) {
    if (topics[i] == topic) {
      return true;
    }
  }
  return false;
}
