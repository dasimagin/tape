#pragma once

#include <tape/core/meta.h>
#include <tape/core/uuid.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tape_reader tape_reader;
typedef struct tape_query tape_query;

// Keep the input buffers immutable and alive until reader_close.
[[nodiscard]] tape_status tape_reader_open(
    const tape_bytes_view meta,
    const tape_bytes_view index,
    const tape_bytes_view data,
    const size_t max_body_size,
    tape_reader** const out);
tape_uuid tape_reader_uuid(const tape_reader* const reader);

// Both views and their contents remain valid until tape_reader_close.
tape_topic_view tape_reader_topics(const tape_reader* const reader);
tape_type_view tape_reader_types(const tape_reader* const reader);

bool tape_reader_finished(const tape_reader* const reader);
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
// Payloads are borrowed until the next call or query_close.
[[nodiscard]] tape_status tape_query_next(
    tape_query* const query,
    tape_topic_id* const out_topic,
    tape_message* const out_message);
// Keep supplied bytes alive until tape_query_message returns TAPE_EOF.
// TAPE_EOF from tape_query_range ends the query.
[[nodiscard]] tape_status tape_query_range(
    tape_query* const query,
    uint64_t* const offset,
    size_t* const length);
[[nodiscard]] tape_status tape_query_supply(tape_query* const query, const tape_bytes_view bytes);
[[nodiscard]] tape_status tape_query_message(
    tape_query* const query,
    tape_topic_id* const out_topic,
    tape_message* const out_message);
void tape_query_close(tape_query* const query);

#ifdef __cplusplus
}
#endif
