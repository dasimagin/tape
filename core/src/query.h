#pragma once

#include "core/src/data/cache.h"
#include "core/src/heap.h"
#include "core/src/index/common.h"
#include "core/src/meta/common.h"
#include <tape/core/query.h>

// Position of the query in one topic.
typedef struct {
  const tape_topic_chunks* topic;
  size_t current_chunk;     // index in the topic
  tape_cached_chunk* chunk; // nullptr until it is needed
  const uint8_t* current;   // next message in the chunk
  const uint8_t* end;       // end of the last message
  tape_timestamp time;      // time of the next message
} tape_topic_cursor;

struct tape_query {
  const tape_meta* meta;
  tape_chunk_cache* cache;
  tape_timeline timeline;
  tape_time_range time;
  bool include_previous;
  size_t max_chunk_bytes;
  tape_status status; // TAPE_EOF at the end or the first error
  tape_heap heap;     // unfinished cursors, the key is the time and the value is the index
  bool returned;      // the caller has the message of the first cursor in the heap
  size_t cursor_count;
  tape_topic_cursor cursors[]; // one per topic with chunks for the query
};
