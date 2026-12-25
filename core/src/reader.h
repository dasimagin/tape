#pragma once

#include "core/src/data/cache.h"
#include "core/src/index/common.h"
#include "core/src/meta/common.h"
#include <tape/core/reader.h>

struct tape_reader {
  tape_meta meta;
  tape_index index;
  tape_chunk_cache cache;
  tape_source source;
  tape_reader_options options;
};

static inline bool valid_topics(
    const tape_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count) {
  if (!topics && count) {
    return false;
  }
  for (size_t i = 0; i < count; ++i) {
    if (topics[i] >= reader->meta.topic_count) {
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
