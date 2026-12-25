#pragma once

#include "core/src/data/reader.h"

// Uncompressed chunk shared by queries.
typedef struct {
  uint64_t offset;          // in data, identifies the chunk
  tape_buffer bytes;        // memory with the messages
  tape_bytes_view messages; // part of bytes
  size_t ref_count;         // cursors on this chunk, it stays in memory while there are any
} tape_cached_chunk;

// Uncompressed chunks in memory.
typedef struct {
  tape_cached_chunk** chunks; // the least recently used is first
  size_t count;
  size_t size;     // bytes in all chunks
  size_t max_size; // chunks without references are freed above it
} tape_chunk_cache;

// Find the chunk in the cache or read it, and add a reference to it.
[[nodiscard]] tape_status tape_chunk_cache_get(
    tape_chunk_cache* const cache,
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_cached_chunk** const out);

// Remove a reference to the chunk. Do not use the chunk after that.
void tape_chunk_cache_release(tape_chunk_cache* const cache, tape_cached_chunk* const chunk);

void tape_chunk_cache_free(tape_chunk_cache* const cache);
