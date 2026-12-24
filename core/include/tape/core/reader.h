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
  size_t max_body_size; // limit for both stored and decoded chunk bodies
} tape_reader_options;

[[nodiscard]] tape_status tape_reader_open(
    const tape_source* const source,
    const tape_reader_options* const options,
    tape_reader** const out);

tape_uuid tape_reader_uuid(const tape_reader* const reader);

// Both views and their contents remain valid until tape_reader_close.
tape_topic_view tape_reader_topics(const tape_reader* const reader);
tape_type_view tape_reader_types(const tape_reader* const reader);

void tape_reader_close(tape_reader* const reader);

// Null topics selects all topics. A non-null pointer with zero count selects none.
// Close queries before closing the reader.
[[nodiscard]] tape_status tape_reader_query(
    const tape_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count,
    const tape_timeline timeline,
    const tape_time_range time,
    tape_query** const out);

// Return the next message in time order on the selected timeline.
// Messages of one topic with equal timestamps keep their write order.
// Payloads are borrowed until the next call or query_close.
[[nodiscard]] tape_status tape_query_next(tape_query* const query, tape_message* const out);

void tape_query_close(tape_query* const query);

#ifdef __cplusplus
}
#endif
