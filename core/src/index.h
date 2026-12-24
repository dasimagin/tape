#pragma once

#include "core/src/index/common.h"

// Caller-owned cursor. Only uuid is intended for inspection.
typedef struct {
  tape_uuid uuid;
  tape_bytes_view remaining;
  uint64_t data_end;
  tape_status status;
} tape_index_reader;

#ifdef __cplusplus
extern "C" {
#endif

// Decode one entry without a file header. Only the first 60 bytes
// are accessed. The caller checks cross-entry order for random access.
[[nodiscard]] tape_status tape_index_decode_entry(
    const tape_bytes_view bytes,
    tape_chunk_descriptor* const out);

// Read the header only. Keep the buffer alive during iteration.
[[nodiscard]] tape_status tape_index_read_buffer(
    const tape_bytes_view buffer,
    tape_index_reader* const reader);
// TAPE_EOF and errors are terminal.
[[nodiscard]] tape_status tape_index_next(
    tape_index_reader* const reader,
    tape_chunk_descriptor* const out);

#ifdef __cplusplus
}
#endif
