#include "core/src/index/reader.h"
#include "core/src/array.h"

#include <stdlib.h>
#include <string.h>

tape_status tape_index_reader_open(const size_t topic_count, tape_index_reader** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  tape_index_reader* const reader = calloc(1, sizeof(*reader));
  if (!reader) {
    return TAPE_NO_MEMORY;
  }
  if (topic_count) {
    reader->index.topics = calloc(topic_count, sizeof(*reader->index.topics));
    if (!reader->index.topics) {
      free(reader);
      return TAPE_NO_MEMORY;
    }
    reader->index.topic_count = topic_count;
  }
  *out = reader;
  return TAPE_OK;
}

// Copy the chunk to its topic. There, chunks must be in time order on both timelines.
static tape_status add_chunk(tape_index* const index, const uint8_t* const bytes) {
  tape_chunk_descriptor chunk;
  memcpy(&chunk, bytes, sizeof(chunk));
  if (chunk.topic_id >= index->topic_count
      || chunk.publish.min > chunk.publish.max
      || chunk.source.min > chunk.source.max) {
    return TAPE_CORRUPTED;
  }
  tape_topic_chunks* const topic = &index->topics[chunk.topic_id];
  if (topic->count) {
    const tape_chunk_descriptor* const last = &topic->chunks[topic->count - 1];
    if (chunk.publish.min < last->publish.max || chunk.source.min < last->source.max) {
      return TAPE_CORRUPTED;
    }
  }
  if (topic->count == topic->capacity) {
    const size_t capacity = topic->capacity ? 2 * topic->capacity : 16;
    tape_chunk_descriptor* const chunks = realloc_array(topic->chunks, capacity, sizeof(*chunks));
    if (!chunks) {
      return TAPE_NO_MEMORY;
    }
    topic->chunks = chunks;
    topic->capacity = capacity;
  }
  topic->chunks[topic->count++] = chunk;
  return TAPE_OK;
}

tape_status tape_index_reader_push(tape_index_reader* const reader, const tape_bytes_view bytes) {
  if (!reader || (bytes.size && !bytes.data)) {
    return TAPE_INVALID;
  }
  if (!bytes.size) {
    return TAPE_OK;
  }
  const uint8_t* p = bytes.data;
  const uint8_t* const end = p + bytes.size;

  // Complete the chunk cut by the end of the previous part.
  if (reader->tail_size) {
    const size_t missing = CHUNK_DESCRIPTOR_SIZE - reader->tail_size;
    const size_t size = missing < bytes.size ? missing : bytes.size;
    memcpy(reader->tail + reader->tail_size, p, size);
    reader->tail_size += size;
    p += size;
    if (reader->tail_size < CHUNK_DESCRIPTOR_SIZE) {
      return TAPE_OK;
    }
    const tape_status status = add_chunk(&reader->index, reader->tail);
    if (status != TAPE_OK) {
      return status;
    }
  }

  for (; (size_t)(end - p) >= CHUNK_DESCRIPTOR_SIZE; p += CHUNK_DESCRIPTOR_SIZE) {
    const tape_status status = add_chunk(&reader->index, p);
    if (status != TAPE_OK) {
      return status;
    }
  }

  // Keep the start of the next chunk.
  reader->tail_size = (size_t)(end - p);
  memcpy(reader->tail, p, reader->tail_size);
  return TAPE_OK;
}

tape_status tape_index_reader_finish(tape_index_reader* const reader) {
  if (!reader) {
    return TAPE_INVALID;
  }
  return reader->tail_size ? TAPE_CORRUPTED : TAPE_OK;
}

tape_status tape_index_reader_stats(
    const tape_index_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count,
    tape_stats* const out) {
  if (!reader || !out || !valid_topics(&reader->index, topics, count)) {
    return TAPE_INVALID;
  }
  // Start with empty ranges.
  tape_stats stats = {
      .publish = {.min = UINT64_MAX, .max = 0},
      .source = {.min = UINT64_MAX, .max = 0},
  };
  for (size_t i = 0; i < reader->index.topic_count; ++i) {
    const tape_topic_chunks* const topic = &reader->index.topics[i];
    if (!topic->count || !has_topic(topics, count, (tape_topic_id)i)) {
      continue;
    }
    const tape_chunk_descriptor* const first = &topic->chunks[0];
    const tape_chunk_descriptor* const last = &topic->chunks[topic->count - 1];
    extend_range(&stats.publish, first->publish.min);
    extend_range(&stats.publish, last->publish.max);
    extend_range(&stats.source, first->source.min);
    extend_range(&stats.source, last->source.max);
    for (size_t j = 0; j < topic->count; ++j) {
      stats.message_count += topic->chunks[j].message_count;
    }
  }
  *out = stats.message_count ? stats : (tape_stats){};
  return TAPE_OK;
}

void tape_index_reader_close(tape_index_reader* const reader) {
  if (!reader) {
    return;
  }
  tape_index_free(&reader->index);
  free(reader);
}
