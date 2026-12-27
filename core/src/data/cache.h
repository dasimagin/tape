#pragma once

#include "core/src/data/reader.h"
#include <tape/core/chunk_cache.h>

// Uncompressed chunk shared by queries.
typedef struct {
  uint64_t offset; // in data, identifies the chunk
  tape_chunk chunk;
  size_t ref_count; // cursors on this chunk, it stays in memory while there are any
} tape_cached_chunk;

struct tape_chunk_cache {
  tape_cached_chunk** chunks; // the least recently used is first
  size_t count;
  size_t size;     // bytes in all chunks
  size_t max_size; // chunks without references are freed above it
};

// Find the chunk and add a reference to it. Return nullptr if it is not in the cache.
[[nodiscard]] tape_cached_chunk* tape_chunk_cache_find(
    const tape_chunk_cache* const cache,
    const uint64_t offset);

// Uncompress a chunk that is not in the cache and add it with one reference.
[[nodiscard]] tape_status tape_chunk_cache_add(
    tape_chunk_cache* const cache,
    const tape_bytes_view bytes,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_cached_chunk** const out);

// Remove a reference to the chunk. Do not use the chunk after that.
void tape_chunk_cache_release(tape_chunk_cache* const cache, tape_cached_chunk* const cached);
