#pragma once

#include <tape/reader.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tape_query tape_query;

// A null topics pointer selects all topics. Non-null with zero count selects
// none. Each cursor is independent. Close queries before closing the reader.
[[nodiscard]] tape_status
tape_reader_query(const tape_reader *reader, const tape_topic_id *topics,
                  size_t count, tape_timeline timeline, tape_time_range time,
                  tape_query **out);
// Resume an exhausted query on a newer snapshot of the same append-only tape.
[[nodiscard]] tape_status tape_reader_resume(const tape_reader *reader,
                                             const tape_query *previous,
                                             tape_query **out);
// Payloads are borrowed until the next call or query_close.
[[nodiscard]] tape_status
tape_query_next(tape_query *query, tape_topic_id *topic, tape_message *message);
// For asynchronous I/O use this sequence instead of query_next. Open the
// reader with the data UUID only. Request a range, supply its bytes and drain
// messages until TAPE_EOF before releasing bytes. EOF from range ends the
// query.
[[nodiscard]] tape_status tape_query_range(tape_query *query, uint64_t *offset,
                                           size_t *length);
[[nodiscard]] tape_status tape_query_supply(tape_query *query,
                                            tape_bytes_view bytes);
[[nodiscard]] tape_status tape_query_message(tape_query *query,
                                             tape_topic_id *topic,
                                             tape_message *message);
void tape_query_close(tape_query *query);

#ifdef __cplusplus
}
#endif
