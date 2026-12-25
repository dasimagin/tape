#pragma once

#include "core/src/data/common.h"
#include <tape/core/io.h>

// Messages of one chunk in the file format.
typedef struct {
  uint8_t* data;
  size_t size;     // bytes used by messages
  size_t capacity; // bytes allocated
  uint64_t message_count;
  tape_time_range publish;
  tape_time_range source;
} tape_chunk_buffer;

[[nodiscard]] tape_status tape_chunk_buffer_add(
    tape_chunk_buffer* const buffer,
    const tape_message* const message);

// Remove all messages, but keep the memory for the next chunk.
void tape_chunk_buffer_clear(tape_chunk_buffer* const buffer);

void tape_chunk_buffer_free(tape_chunk_buffer* const buffer);
