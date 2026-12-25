#include "core/src/data/cache.h"
#include "core/src/array.h"

// Return the buffer that has the messages.
static tape_buffer* message_buffer(tape_chunk* const chunk, const tape_compression compression) {
  switch (compression) {
    case TAPE_COMPRESSION_NONE:
      return &chunk->compressed;
    case TAPE_COMPRESSION_LZ4:
    case TAPE_COMPRESSION_ZSTD:
      return &chunk->uncompressed;
  }
  __builtin_unreachable();
}

static tape_status read_chunk(
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_cached_chunk* const out) {
  tape_chunk chunk = {};
  const tape_status status =
      tape_chunk_read(input, descriptor, compression, max_chunk_bytes, &chunk);
  if (status == TAPE_OK) {
    // Take the buffer, the other one is freed.
    tape_buffer* const bytes = message_buffer(&chunk, compression);
    out->offset = descriptor->offset;
    out->bytes = *bytes;
    out->messages = (tape_bytes_view){chunk.current, (size_t)(chunk.end - chunk.current)};
    *bytes = (tape_buffer){};
  }
  tape_chunk_free(&chunk);
  return status;
}

static void free_chunk(tape_cached_chunk* const chunk) {
  tape_buffer_free(&chunk->bytes);
  free(chunk);
}

// Free the least recently used chunks without references until the rest fits the limit.
static void evict(tape_chunk_cache* const cache) {
  size_t kept = 0;
  for (size_t i = 0; i < cache->count; ++i) {
    tape_cached_chunk* const chunk = cache->chunks[i];
    if (cache->size > cache->max_size && !chunk->ref_count) {
      cache->size -= chunk->bytes.capacity;
      free_chunk(chunk);
    } else {
      cache->chunks[kept++] = chunk;
    }
  }
  cache->count = kept;
}

tape_status tape_chunk_cache_get(
    tape_chunk_cache* const cache,
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_cached_chunk** const out) {
  for (size_t i = 0; i < cache->count; ++i) {
    tape_cached_chunk* const chunk = cache->chunks[i];
    if (chunk->offset == descriptor->offset) {
      ++chunk->ref_count;
      *out = chunk;
      return TAPE_OK;
    }
  }

  tape_cached_chunk** const chunks =
      realloc_array(cache->chunks, cache->count + 1, sizeof(*chunks));
  if (!chunks) {
    return TAPE_NO_MEMORY;
  }
  cache->chunks = chunks;
  tape_cached_chunk* const chunk = calloc(1, sizeof(*chunk));
  if (!chunk) {
    return TAPE_NO_MEMORY;
  }
  const tape_status status = read_chunk(input, descriptor, compression, max_chunk_bytes, chunk);
  if (status != TAPE_OK) {
    free(chunk);
    return status;
  }
  chunk->ref_count = 1;
  cache->chunks[cache->count++] = chunk;
  cache->size += chunk->bytes.capacity;
  evict(cache);
  *out = chunk;
  return TAPE_OK;
}

void tape_chunk_cache_release(tape_chunk_cache* const cache, tape_cached_chunk* const chunk) {
  if (--chunk->ref_count) {
    return;
  }
  // Move the chunk to the end as the most recently used.
  size_t i = 0;
  while (cache->chunks[i] != chunk) {
    ++i;
  }
  for (; i + 1 < cache->count; ++i) {
    cache->chunks[i] = cache->chunks[i + 1];
  }
  cache->chunks[i] = chunk;
  evict(cache);
}

void tape_chunk_cache_free(tape_chunk_cache* const cache) {
  for (size_t i = 0; i < cache->count; ++i) {
    free_chunk(cache->chunks[i]);
  }
  free(cache->chunks);
  *cache = (tape_chunk_cache){};
}
