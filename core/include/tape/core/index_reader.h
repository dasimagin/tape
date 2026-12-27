#pragma once

#include <tape/core/common.h>

typedef struct tape_index_reader tape_index_reader;

typedef struct {
  tape_time_range publish;
  tape_time_range source;
  uint64_t message_count;
} tape_stats;

#ifdef __cplusplus
extern "C" {
#endif

// Pass the number of topics in meta.
[[nodiscard]] tape_status tape_index_reader_open(
    const size_t topic_count,
    tape_index_reader** const out);

// Parse the next part of the file after the header. It can have any size.
[[nodiscard]] tape_status tape_index_reader_push(
    tape_index_reader* const reader,
    const tape_bytes_view bytes);

// Check that the file is complete.
[[nodiscard]] tape_status tape_index_reader_finish(tape_index_reader* const reader);

// Zero count selects all topics. Ranges are zero if there are no messages.
[[nodiscard]] tape_status tape_index_reader_stats(
    const tape_index_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count,
    tape_stats* const out);

void tape_index_reader_close(tape_index_reader* const reader);

#ifdef __cplusplus
}
#endif
