#pragma once

#include <stdio.h>

#include "core/src/meta.h"

#ifdef __cplusplus
extern "C" {
#endif

// Use binary mode. The caller owns the file, including flush and close.
[[nodiscard]] tape_status tape_meta_read_file(FILE* const file, const tape_meta** const out);
[[nodiscard]] tape_status tape_meta_read_file_prefix(FILE* const file, const tape_meta** const out);
[[nodiscard]] tape_status tape_meta_write_file(const tape_meta* const meta, FILE* const file);

// Open in binary append mode or position the file at EOF before appending.
[[nodiscard]] tape_status tape_meta_append_type_file(
    const tape_type_descriptor* const type,
    FILE* const file);
[[nodiscard]] tape_status tape_meta_append_topic_file(
    const tape_topic_descriptor* const topic,
    FILE* const file);
[[nodiscard]] tape_status tape_meta_append_segment_file(
    const tape_index_segment* const segment,
    FILE* const file);

#ifdef __cplusplus
}
#endif
