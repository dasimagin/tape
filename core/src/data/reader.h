#pragma once

#include "core/src/buffer.h"
#include "core/src/data/common.h"
#include "core/src/index/common.h"
#include <tape/core/io.h>
#include <tape/core/meta.h>

// Message in the chunk.
typedef struct {
  tape_timestamp time; // on the timeline of the query
  const uint8_t* data; // header and payload
} tape_timed_message_ptr;

// Chunk in memory with its messages in time order.
typedef struct {
  tape_topic_id topic_id;
  tape_buffer compressed;           // header and body as in the file
  tape_buffer uncompressed;         // not used without compression
  tape_timed_message_ptr* messages; // only from the time range
  size_t count;
  size_t current;
} tape_chunk;

// Read the chunk and find its messages in the time range.
// A chunk that was read before is replaced and its memory is reused.
// Free the chunk even on failure.
[[nodiscard]] tape_status tape_chunk_read(
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    const tape_timeline timeline,
    const tape_time_range time,
    tape_chunk* const chunk);

// Return TAPE_EOF after the last message.
// The payload stays valid until the chunk is replaced or freed.
[[nodiscard]] tape_status tape_chunk_next(tape_chunk* const chunk, tape_message* const out);

void tape_chunk_free(tape_chunk* const chunk);
