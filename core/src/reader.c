#include "core/src/reader.h"
#include "core/src/data/reader.h"
#include "core/src/index/reader.h"
#include "core/src/meta/reader.h"
#include <tape/core.h>

#include <stdlib.h>
#include <string.h>

static tape_status check_header(
    const tape_input* const input,
    const uint8_t* const magic,
    const tape_uuid expected) {
  uint8_t bytes[sizeof(file_header)];
  tape_status status = tape_read_at(input, 0, bytes, sizeof(bytes));
  if (status != TAPE_OK) {
    return status;
  }
  tape_uuid uuid;
  status = tape_read_header(magic, (tape_bytes_view){bytes, sizeof(bytes)}, &uuid);
  if (status != TAPE_OK) {
    return status;
  }
  return memcmp(uuid.bytes, expected.bytes, sizeof(uuid.bytes)) ? TAPE_CORRUPTED : TAPE_OK;
}

tape_status tape_reader_open(
    const tape_source* const source,
    const tape_reader_options* const options,
    tape_reader** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!source || !source->meta.read || !source->index.read || !source->data.read) {
    return TAPE_INVALID;
  }
  tape_reader* const reader = calloc(1, sizeof(*reader));
  if (!reader) {
    return TAPE_NO_MEMORY;
  }
  reader->source = *source;
  reader->options = options ? *options
                            : (tape_reader_options){
                                  .max_chunk_bytes = 256 << 20,
                                  .max_cache_bytes = 256 << 20,
                              };
  reader->cache.max_size = reader->options.max_cache_bytes;
  tape_status status = tape_meta_read(&reader->source.meta, &reader->meta);
  if (status == TAPE_OK) {
    status = tape_index_read(&reader->source.index, reader->meta.topic_count, &reader->index);
  }
  const tape_uuid uuid = reader->meta.uuid;
  if (status == TAPE_OK && memcmp(reader->index.uuid.bytes, uuid.bytes, sizeof(uuid.bytes))) {
    status = TAPE_CORRUPTED;
  }
  if (status == TAPE_OK) {
    status = check_header(&reader->source.data, DATA_MAGIC, uuid);
  }
  if (status != TAPE_OK) {
    tape_reader_close(reader);
    return status;
  }
  *out = reader;
  return TAPE_OK;
}

tape_uuid tape_reader_uuid(const tape_reader* const reader) {
  return reader ? reader->meta.uuid : (tape_uuid){};
}

tape_topic_view tape_reader_topics(const tape_reader* const reader) {
  if (!reader) {
    return (tape_topic_view){};
  }
  return (tape_topic_view){reader->meta.topics, reader->meta.topic_count};
}

tape_type_view tape_reader_types(const tape_reader* const reader) {
  if (!reader) {
    return (tape_type_view){};
  }
  return (tape_type_view){reader->meta.types, reader->meta.type_count};
}

tape_status tape_reader_stats(
    const tape_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count,
    tape_stats* const out) {
  if (!reader || !out || !valid_topics(reader, topics, count)) {
    return TAPE_INVALID;
  }
  // Start with empty ranges.
  tape_stats stats = {
      .publish = {.min = UINT64_MAX, .max = 0},
      .source = {.min = UINT64_MAX, .max = 0},
  };
  for (size_t i = 0; i < reader->meta.topic_count; ++i) {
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

void tape_reader_close(tape_reader* const reader) {
  if (!reader) {
    return;
  }
  tape_chunk_cache_free(&reader->cache);
  tape_index_free(&reader->index);
  tape_meta_free(&reader->meta);
  free(reader);
}
