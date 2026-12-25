#include "core/src/data/reader.h"
#include "core/src/index/reader.h"
#include "core/src/meta/reader.h"
#include <tape/core.h>

#include <stdlib.h>
#include <string.h>

struct tape_reader {
  tape_meta meta;
  tape_index index;
  tape_source source;
  tape_reader_options options;
};

struct tape_query {
  const tape_reader* reader;
  size_t next_chunk; // position in the index
  tape_chunk chunk;
  tape_timeline timeline;
  tape_time_range time;
  tape_status status;
  size_t topic_count;
  tape_topic_id topics[];
};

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

// Check that both files belong to one recording and all chunks have a topic.
static bool matches(const tape_index* const index, const tape_meta* const meta) {
  if (memcmp(index->uuid.bytes, meta->uuid.bytes, sizeof(meta->uuid.bytes))) {
    return false;
  }
  for (size_t i = 0; i < index->chunk_count; ++i) {
    if (index->chunks[i].topic_id >= meta->topic_count) {
      return false;
    }
  }
  return true;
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
  reader->options = options ? *options : (tape_reader_options){.max_chunk_bytes = 256 << 20};
  tape_status status = tape_meta_read(&reader->source.meta, &reader->meta);
  if (status == TAPE_OK) {
    status = tape_index_read(&reader->source.index, &reader->index);
  }
  if (status == TAPE_OK && !matches(&reader->index, &reader->meta)) {
    status = TAPE_CORRUPTED;
  }
  if (status == TAPE_OK) {
    status = check_header(&reader->source.data, DATA_MAGIC, reader->meta.uuid);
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

static bool valid_topics(
    const tape_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count) {
  if (!topics && count) {
    return false;
  }
  for (size_t i = 0; i < count; ++i) {
    if (topics[i] >= reader->meta.topic_count) {
      return false;
    }
  }
  return true;
}

// An empty list has all topics.
static bool has_topic(
    const tape_topic_id* const topics,
    const size_t count,
    const tape_topic_id topic) {
  if (!count) {
    return true;
  }
  for (size_t i = 0; i < count; ++i) {
    if (topics[i] == topic) {
      return true;
    }
  }
  return false;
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
  for (size_t i = 0; i < reader->index.chunk_count; ++i) {
    const tape_chunk_descriptor* const chunk = &reader->index.chunks[i];
    if (!has_topic(topics, count, chunk->topic_id)) {
      continue;
    }
    extend_range(&stats.publish, chunk->publish.min);
    extend_range(&stats.publish, chunk->publish.max);
    extend_range(&stats.source, chunk->source.min);
    extend_range(&stats.source, chunk->source.max);
    stats.message_count += chunk->message_count;
  }
  *out = stats.message_count ? stats : (tape_stats){};
  return TAPE_OK;
}

void tape_reader_close(tape_reader* const reader) {
  if (!reader) {
    return;
  }
  tape_index_free(&reader->index);
  tape_meta_free(&reader->meta);
  free(reader);
}

tape_status tape_reader_query(
    const tape_reader* const reader,
    const tape_query_options* const options,
    tape_query** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  // include_previous is not implemented yet.
  if (!reader
      || !options
      || !valid_topics(reader, options->topics, options->topic_count)
      || options->time.min > options->time.max
      || (options->timeline != TAPE_PUBLISH_TIME && options->timeline != TAPE_SOURCE_TIME)
      || options->include_previous) {
    return TAPE_INVALID;
  }
  const size_t topics_size = options->topic_count * sizeof(tape_topic_id);
  tape_query* const query = calloc(1, sizeof(*query) + topics_size);
  if (!query) {
    return TAPE_NO_MEMORY;
  }
  query->reader = reader;
  query->timeline = options->timeline;
  query->time = options->time;
  query->topic_count = options->topic_count;
  if (topics_size) {
    memcpy(query->topics, options->topics, topics_size);
  }
  *out = query;
  return TAPE_OK;
}

// Check that the chunk may have messages for the query.
static bool overlaps(const tape_query* const query, const tape_chunk_descriptor* const chunk) {
  const tape_time_range time =
      query->timeline == TAPE_PUBLISH_TIME ? chunk->publish : chunk->source;
  return time.min <= query->time.max && query->time.min <= time.max;
}

static tape_status read_next_chunk(tape_query* const query) {
  const tape_reader* const reader = query->reader;
  while (query->next_chunk < reader->index.chunk_count) {
    const tape_chunk_descriptor* const chunk = &reader->index.chunks[query->next_chunk++];
    if (has_topic(query->topics, query->topic_count, chunk->topic_id) && overlaps(query, chunk)) {
      return tape_chunk_read(
          &reader->source.data,
          chunk,
          reader->meta.topics[chunk->topic_id].compression,
          reader->options.max_chunk_bytes,
          &query->chunk);
    }
  }
  return TAPE_EOF;
}

tape_status tape_query_next(tape_query* const query, tape_message* const out) {
  if (!query || !out) {
    return TAPE_INVALID;
  }
  while (query->status == TAPE_OK) {
    tape_message message;
    query->status = tape_chunk_next(&query->chunk, &message);
    if (query->status == TAPE_EOF) {
      query->status = read_next_chunk(query);
      continue;
    }
    if (query->status != TAPE_OK) {
      break;
    }
    const tape_timestamp stamp =
        query->timeline == TAPE_PUBLISH_TIME ? message.publish_ts : message.source_ts;
    if (query->time.min <= stamp && stamp <= query->time.max) {
      *out = message;
      return TAPE_OK;
    }
  }
  return query->status;
}

void tape_query_close(tape_query* const query) {
  if (!query) {
    return;
  }
  tape_chunk_free(&query->chunk);
  free(query);
}
