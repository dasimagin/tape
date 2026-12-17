#pragma once

#include <stdio.h>

#include "core/src/index.h"

#ifdef __cplusplus
extern "C" {
#endif

// Binary files, current position. The caller owns flush and close.
[[nodiscard]] tape_status tape_index_read_file(FILE *file,
                                               tape_index_reader *reader);
// For random access, position the file at an entry boundary before calling.
[[nodiscard]] tape_status
tape_index_read_entry_file(FILE *file, tape_chunk_descriptor *out);
[[nodiscard]] tape_status tape_index_write_file(const tape_index *index,
                                                FILE *file);
[[nodiscard]] tape_status tape_index_append_stop_file(FILE *file);
[[nodiscard]] tape_status
tape_index_append_entry_file(const tape_chunk_descriptor *entry, FILE *file);

#ifdef __cplusplus
}
#endif
