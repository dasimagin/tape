#pragma once

#include "core/src/buffer.h"
#include "core/src/data/common.h"
#include "core/src/index/common.h"
#include <tape/core/meta.h>

// Uncompressed chunk.
typedef struct {
  tape_buffer bytes;        // memory with the messages
  tape_bytes_view messages; // part of bytes
} tape_chunk;

// Uncompress the chunk or copy its messages if they are not compressed.
// The result is empty on failure.
[[nodiscard]] tape_status tape_chunk_read(
    const tape_bytes_view bytes,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_chunk* const out);

void tape_chunk_free(tape_chunk* const chunk);
