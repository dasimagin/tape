#pragma once

#include <tape/core/meta.h>

typedef struct tape_meta_reader tape_meta_reader;

#ifdef __cplusplus
extern "C" {
#endif

[[nodiscard]] tape_status tape_meta_reader_open(tape_meta_reader** const out);

// Parse the next part of the file after the header. It can have any size.
[[nodiscard]] tape_status tape_meta_reader_push(
    tape_meta_reader* const reader,
    const tape_bytes_view bytes);

// Check that the file is complete.
[[nodiscard]] tape_status tape_meta_reader_finish(tape_meta_reader* const reader);

// Both views and their contents remain valid until tape_meta_reader_close.
tape_topic_view tape_meta_reader_topics(const tape_meta_reader* const reader);
tape_type_view tape_meta_reader_types(const tape_meta_reader* const reader);

void tape_meta_reader_close(tape_meta_reader* const reader);

#ifdef __cplusplus
}
#endif
