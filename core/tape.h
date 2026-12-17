#pragma once

#include "core/data.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tape_writer tape_writer;
typedef struct tape_reader tape_reader;
typedef struct tape_query tape_query;

typedef struct {
    tape_write_fn write;
    void *context;
    // Optional. Return false on failure.
    bool (*flush)(void *context);
} tape_sink;

typedef struct {
    size_t chunk_bytes;
    size_t chunk_messages;   // Zero disables the message count limit.
    size_t segment_entries;  // Zero disables index segments.
} tape_writer_options;

// Sinks remain caller-owned. Initialize fresh streams at offset zero.
[[nodiscard]] tape_status tape_writer_open(tape_uuid uuid, tape_sink meta, tape_sink index,
                                          tape_sink data, tape_writer_options options, tape_writer **out);
// Names, schemas and messages are copied before returning. Input ids are ignored.
[[nodiscard]] tape_status tape_writer_add_topic(tape_writer *writer, tape_string_view name,
                                               const tape_type_descriptor *type,
                                               tape_compression compression, tape_topic_id *id);
[[nodiscard]] tape_status tape_writer_write(tape_writer *writer, tape_topic_id topic,
                                           tape_message message);
[[nodiscard]] tape_status tape_writer_flush(tape_writer *writer);
// Flush and consume the writer, including on failure.
[[nodiscard]] tape_status tape_writer_close(tape_writer *writer);

// Keep the input buffers immutable and alive until reader_close.
[[nodiscard]] tape_status tape_reader_open(tape_bytes meta, tape_bytes index, tape_bytes data,
                                          size_t max_body_size, tape_reader **out);
const tape_meta *tape_reader_meta(const tape_reader *reader);
bool tape_reader_finished(const tape_reader *reader);
void tape_reader_close(tape_reader *reader);

// A null topics pointer selects all topics. Non-null with zero count selects none.
// Each cursor is independent. Close queries before closing the reader.
[[nodiscard]] tape_status tape_reader_query(const tape_reader *reader, const tape_topic_id *topics,
                                           size_t count, tape_timeline timeline,
                                           tape_time_range time, tape_query **out);
// Resume an exhausted query on a newer snapshot of the same append-only tape.
[[nodiscard]] tape_status tape_reader_resume(const tape_reader *reader, const tape_query *previous,
                                            tape_query **out);
// Payloads are borrowed until the next call or query_close.
[[nodiscard]] tape_status tape_query_next(tape_query *query, tape_topic_id *topic,
                                         tape_message *message);
// For asynchronous I/O use this sequence instead of query_next. Open the
// reader with the data UUID only. Request a range, supply its bytes and drain
// messages until TAPE_EOF before releasing bytes. EOF from range ends the query.
[[nodiscard]] tape_status tape_query_range(tape_query *query, uint64_t *offset, size_t *length);
[[nodiscard]] tape_status tape_query_supply(tape_query *query, tape_bytes bytes);
[[nodiscard]] tape_status tape_query_message(tape_query *query, tape_topic_id *topic,
                                            tape_message *message);
void tape_query_close(tape_query *query);

#ifdef __cplusplus
}
#endif
