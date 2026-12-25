#pragma once

#include <tape/core/io.h>
#include <tape/core/meta.h>
#include <tape/core/uuid.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tape_reader tape_reader;
typedef struct tape_query tape_query;

typedef struct {
  size_t max_chunk_bytes; // limit for both compressed and uncompressed chunk bodies
} tape_reader_options;

[[nodiscard]] tape_status tape_reader_open(
    const tape_source* const source,
    const tape_reader_options* const options,
    tape_reader** const out);

tape_uuid tape_reader_uuid(const tape_reader* const reader);

// Both views and their contents remain valid until tape_reader_close.
tape_topic_view tape_reader_topics(const tape_reader* const reader);
tape_type_view tape_reader_types(const tape_reader* const reader);

typedef struct {
  tape_time_range publish;
  tape_time_range source;
  uint64_t message_count;
} tape_stats;

// Zero count selects all topics. Ranges are zero if there are no messages.
[[nodiscard]] tape_status tape_reader_stats(
    const tape_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count,
    tape_stats* const out);

void tape_reader_close(tape_reader* const reader);

typedef struct {
  const tape_topic_id* topics;
  size_t topic_count; // zero selects all topics
  tape_timeline timeline;
  tape_time_range time;
  bool include_previous; // add the last message of each topic before time.min
} tape_query_options;

// The query copies the options. Close queries before closing the reader.
[[nodiscard]] tape_status tape_reader_query(
    const tape_reader* const reader,
    const tape_query_options* const options,
    tape_query** const out);

// Return the next message in time order on the selected timeline.
// Messages of one topic with equal timestamps keep their write order.
// Payloads are borrowed until the next call or query_close.
[[nodiscard]] tape_status tape_query_next(tape_query* const query, tape_message* const out);

void tape_query_close(tape_query* const query);

#ifdef __cplusplus
}
#endif
