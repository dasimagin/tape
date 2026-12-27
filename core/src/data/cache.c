#include "core/src/data/cache.h"
#include "core/src/array.h"

static void free_cached(tape_cached_chunk* const cached) {
  tape_chunk_free(&cached->chunk);
  free(cached);
}

// Free the least recently used chunks without references until the rest fits the limit.
static void evict(tape_chunk_cache* const cache) {
  size_t kept = 0;
  for (size_t i = 0; i < cache->count; ++i) {
    tape_cached_chunk* const cached = cache->chunks[i];
    if (cache->size > cache->max_size && !cached->ref_count) {
      cache->size -= cached->chunk.bytes.capacity;
      free_cached(cached);
    } else {
      cache->chunks[kept++] = cached;
    }
  }
  cache->count = kept;
}

tape_status tape_chunk_cache_open(const size_t max_bytes, tape_chunk_cache** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = calloc(1, sizeof(**out));
  if (!*out) {
    return TAPE_NO_MEMORY;
  }
  (*out)->max_size = max_bytes;
  return TAPE_OK;
}

tape_cached_chunk* tape_chunk_cache_find(
    const tape_chunk_cache* const cache,
    const uint64_t offset) {
  for (size_t i = 0; i < cache->count; ++i) {
    tape_cached_chunk* const cached = cache->chunks[i];
    if (cached->offset == offset) {
      ++cached->ref_count;
      return cached;
    }
  }
  return nullptr;
}

tape_status tape_chunk_cache_add(
    tape_chunk_cache* const cache,
    const tape_bytes_view bytes,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_cached_chunk** const out) {
  tape_cached_chunk** const chunks =
      realloc_array(cache->chunks, cache->count + 1, sizeof(*chunks));
  if (!chunks) {
    return TAPE_NO_MEMORY;
  }
  cache->chunks = chunks;
  tape_cached_chunk* const cached = calloc(1, sizeof(*cached));
  if (!cached) {
    return TAPE_NO_MEMORY;
  }
  const tape_status status =
      tape_chunk_read(bytes, descriptor, compression, max_chunk_bytes, &cached->chunk);
  if (status != TAPE_OK) {
    free(cached);
    return status;
  }
  cached->offset = descriptor->offset;
  cached->ref_count = 1;
  cache->chunks[cache->count++] = cached;
  cache->size += cached->chunk.bytes.capacity;
  evict(cache);
  *out = cached;
  return TAPE_OK;
}

void tape_chunk_cache_release(tape_chunk_cache* const cache, tape_cached_chunk* const cached) {
  if (--cached->ref_count) {
    return;
  }
  // Move the chunk to the end as the most recently used.
  size_t i = 0;
  while (cache->chunks[i] != cached) {
    ++i;
  }
  for (; i + 1 < cache->count; ++i) {
    cache->chunks[i] = cache->chunks[i + 1];
  }
  cache->chunks[i] = cached;
  evict(cache);
}

void tape_chunk_cache_close(tape_chunk_cache* const cache) {
  if (!cache) {
    return;
  }
  for (size_t i = 0; i < cache->count; ++i) {
    free_cached(cache->chunks[i]);
  }
  free(cache->chunks);
  free(cache);
}
