#pragma once

#include <tape/core/chunk_cache.h>
#include <tape/core/index_reader.h>
#include <tape/core/meta_reader.h>

typedef struct tape_query tape_query;

typedef struct {
  const tape_topic_id* topics;
  size_t topic_count; // zero selects all topics
  tape_timeline timeline;
  tape_time_range time;
  bool include_previous;  // add the last message before time.min from each topic
  size_t max_chunk_bytes; // limit for both compressed and uncompressed chunk bodies
} tape_query_options;

// Part of a file.
typedef struct {
  uint64_t offset;
  size_t size;
} tape_byte_range;

#ifdef __cplusplus
extern "C" {
#endif

// Finish both readers first. The query copies the options.
// Close the query before the readers and the cache.
[[nodiscard]] tape_status tape_query_open(
    const tape_meta_reader* const meta,
    const tape_index_reader* const index,
    tape_chunk_cache* const cache,
    const tape_query_options* const options,
    tape_query** const out);

// Get the next message in time order on the selected timeline.
// Messages of one topic with equal timestamps keep their write order.
// Payloads are borrowed until the next call or tape_query_close.
// TAPE_NEED_CHUNK sets needed instead. Add these bytes of data and call again.
[[nodiscard]] tape_status tape_query_next(
    tape_query* const query,
    tape_message* const message,
    tape_byte_range* const needed);

// Add all needed bytes at once. The query copies what it needs.
[[nodiscard]] tape_status tape_query_add_chunk(
    tape_query* const query,
    const tape_bytes_view bytes);

void tape_query_close(tape_query* const query);

#ifdef __cplusplus
}
#endif
