#pragma once

#include "core/src/buffer.h"
#include "core/src/data/common.h"
#include "core/src/index/common.h"
#include <tape/core/io.h>
#include <tape/core/meta.h>

// Uncompressed chunk and the position in it.
typedef struct {
  tape_topic_id topic_id;
  tape_buffer compressed;   // header and body as in the file
  tape_buffer uncompressed; // not used without compression
  const uint8_t* current;   // next message in one of the buffers
  const uint8_t* end;       // end of the last message
} tape_chunk;

// Read and uncompress the chunk. A chunk that was read before is replaced and its memory is reused.
// Free the chunk even on failure.
[[nodiscard]] tape_status tape_chunk_read(
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_chunk* const chunk);

// Return TAPE_EOF after the last message.
// The payload stays valid until the chunk is replaced or freed.
[[nodiscard]] tape_status tape_chunk_next(tape_chunk* const chunk, tape_message* const out);

void tape_chunk_free(tape_chunk* const chunk);
