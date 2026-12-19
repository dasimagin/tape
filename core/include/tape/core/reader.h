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
    tape_bytes_view meta,
    tape_bytes_view index,
    tape_bytes_view data,
    size_t max_body_size,
    tape_reader **out);
tape_uuid tape_reader_uuid(const tape_reader *reader);

// Both views and their contents remain valid until tape_reader_close.
tape_topic_view tape_reader_topics(const tape_reader *reader);
tape_type_view tape_reader_types(const tape_reader *reader);

bool tape_reader_finished(const tape_reader *reader);
void tape_reader_close(tape_reader *reader);

// Null topics selects all topics. A non-null pointer with zero count selects none.
// Close queries before closing the reader.
[[nodiscard]] tape_status tape_reader_query(
    const tape_reader *reader,
    const tape_topic_id *topics,
    size_t count,
    tape_timeline timeline,
    tape_time_range time,
    tape_query **out);
// Payloads are borrowed until the next call or query_close.
[[nodiscard]] tape_status tape_query_next(
    tape_query *query,
    tape_topic_id *out_topic,
    tape_message *out_message);
// Keep supplied bytes alive until tape_query_message returns TAPE_EOF.
// TAPE_EOF from tape_query_range ends the query.
[[nodiscard]] tape_status tape_query_range(tape_query *query, uint64_t *offset, size_t *length);
[[nodiscard]] tape_status tape_query_supply(tape_query *query, tape_bytes_view bytes);
[[nodiscard]] tape_status tape_query_message(
    tape_query *query,
    tape_topic_id *out_topic,
    tape_message *out_message);
void tape_query_close(tape_query *query);

#ifdef __cplusplus
}
#endif
