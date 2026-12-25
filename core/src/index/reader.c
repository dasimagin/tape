#include "core/src/index/reader.h"

#include <stdlib.h>

// Chunks must have a topic, be nonempty, ordered by offset and disjoint.
static bool valid_chunks(
    const tape_chunk_descriptor* const chunks,
    const size_t count,
    const size_t topic_count) {
  uint64_t end = sizeof(file_header);
  for (size_t i = 0; i < count; ++i) {
    const tape_chunk_descriptor* const chunk = &chunks[i];
    if (chunk->topic_id >= topic_count
        || chunk->offset < end
        || !chunk->length
        || chunk->length > UINT64_MAX - chunk->offset
        || chunk->publish.min > chunk->publish.max
        || chunk->source.min > chunk->source.max) {
      return false;
    }
    end = chunk->offset + chunk->length;
  }
  return true;
}

// Copy the chunks to their topics. Within a topic, they must be in time order on both timelines.
static tape_status group_chunks(
    const tape_chunk_descriptor* const chunks,
    const size_t count,
    tape_index* const out) {
  for (size_t i = 0; i < count; ++i) {
    ++out->topics[chunks[i].topic_id].count;
  }
  for (size_t i = 0; i < out->topic_count; ++i) {
    tape_topic_chunks* const topic = &out->topics[i];
    if (!topic->count) {
      continue;
    }
    topic->chunks = malloc(topic->count * sizeof(*topic->chunks));
    if (!topic->chunks) {
      return TAPE_NO_MEMORY;
    }
    topic->count = 0;
  }
  for (size_t i = 0; i < count; ++i) {
    const tape_chunk_descriptor* const chunk = &chunks[i];
    tape_topic_chunks* const topic = &out->topics[chunk->topic_id];
    if (topic->count) {
      const tape_chunk_descriptor* const last = &topic->chunks[topic->count - 1];
      if (chunk->publish.min < last->publish.max || chunk->source.min < last->source.max) {
        return TAPE_CORRUPTED;
      }
    }
    topic->chunks[topic->count++] = *chunk;
  }
  return TAPE_OK;
}

tape_status tape_index_read(
    const tape_input* const input,
    const size_t topic_count,
    tape_index* const out) {
  *out = (tape_index){};
  uint8_t header[sizeof(file_header)];
  tape_status status = tape_read_at(input, 0, header, sizeof(header));
  if (status == TAPE_OK) {
    status = tape_read_header(INDEX_MAGIC, (tape_bytes_view){header, sizeof(header)}, &out->uuid);
  }
  if (status != TAPE_OK) {
    return status;
  }
  if (topic_count) {
    out->topics = calloc(topic_count, sizeof(*out->topics));
    if (!out->topics) {
      return TAPE_NO_MEMORY;
    }
    out->topic_count = topic_count;
  }

  const uint64_t size = input->size - sizeof(header);
  if (size % sizeof(tape_chunk_descriptor)) {
    return TAPE_CORRUPTED;
  }
  if (size > SIZE_MAX) {
    return TAPE_TOO_LARGE;
  }
  if (!size) {
    return TAPE_OK;
  }
  tape_chunk_descriptor* const chunks = malloc((size_t)size);
  if (!chunks) {
    return TAPE_NO_MEMORY;
  }
  const size_t count = (size_t)size / sizeof(*chunks);
  status = tape_read_at(input, sizeof(header), (uint8_t*)chunks, (size_t)size);
  if (status == TAPE_OK && !valid_chunks(chunks, count, topic_count)) {
    status = TAPE_CORRUPTED;
  }
  if (status == TAPE_OK) {
    status = group_chunks(chunks, count, out);
  }
  free(chunks);
  return status;
}
