#include "core/src/index/reader.h"
#include "core/src/data.h"
#include "core/src/header.h"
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
  tape_data_reader data;
  tape_timeline timeline;
  tape_time_range time;
  tape_bytes_view messages;
  tape_chunk_descriptor entry;
  tape_status status;
  size_t count;
  tape_topic_id topics[];
};

static tape_status check_header(
    const tape_input* const input,
    const uint8_t* const magic,
    const tape_uuid expected) {
  uint8_t bytes[sizeof(file_header)];
  tape_status status = read_at(input, 0, bytes, sizeof(bytes));
  if (status != TAPE_OK) {
    return status;
  }
  tape_uuid uuid;
  status = read_header(magic, (tape_bytes_view){bytes, sizeof(bytes)}, &uuid);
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
  tape_reader* const r = calloc(1, sizeof *r);
  if (!r) {
    return TAPE_NO_MEMORY;
  }
  r->source = *source;
  r->options = options ? *options : (tape_reader_options){.max_chunk_bytes = 256 << 20};
  tape_status status = tape_meta_read(&r->source.meta, &r->meta);
  if (status == TAPE_OK) {
    status = tape_index_read(&r->source.index, &r->index);
  }
  if (status == TAPE_OK
      && memcmp(r->index.uuid.bytes, r->meta.uuid.bytes, sizeof(r->meta.uuid.bytes))) {
    status = TAPE_CORRUPTED;
  }
  if (status == TAPE_OK) {
    status = check_header(&r->source.data, DATA_MAGIC, r->meta.uuid);
  }
  if (status != TAPE_OK) {
    tape_reader_close(r);
    return status;
  }
  *out = r;
  return TAPE_OK;
}

tape_uuid tape_reader_uuid(const tape_reader* const r) { return r ? r->meta.uuid : (tape_uuid){}; }

tape_topic_view tape_reader_topics(const tape_reader* const r) {
  if (!r) {
    return (tape_topic_view){};
  }
  return (tape_topic_view){r->meta.topics, r->meta.topic_count};
}

tape_type_view tape_reader_types(const tape_reader* const r) {
  if (!r) {
    return (tape_type_view){};
  }
  return (tape_type_view){r->meta.types, r->meta.type_count};
}

void tape_reader_close(tape_reader* const r) {
  if (!r) {
    return;
  }
  tape_index_free(&r->index);
  tape_meta_free(&r->meta);
  free(r);
}

tape_status tape_reader_query(
    const tape_reader* const r,
    const tape_query_options* const options,
    tape_query** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  // include_previous is not implemented yet.
  if (!r
      || !options
      || (!options->topics && options->topic_count)
      || options->time.min > options->time.max
      || (options->timeline != TAPE_PUBLISH_TIME && options->timeline != TAPE_SOURCE_TIME)
      || options->include_previous) {
    return TAPE_INVALID;
  }
  const tape_topic_id* const topics = options->topics;
  const size_t count = options->topic_count;
  if (count > (SIZE_MAX - sizeof(tape_query)) / sizeof *topics) {
    return TAPE_INVALID;
  }
  for (size_t i = 0; i < count; ++i) {
    if (topics[i] >= r->meta.topic_count) {
      return TAPE_INVALID;
    }
  }
  tape_query* const q = calloc(1, sizeof *q + count * sizeof *topics);
  if (!q) {
    return TAPE_NO_MEMORY;
  }
  q->reader = r;
  q->data.meta = &r->meta;
  q->data.max_body_size = r->options.max_chunk_bytes;
  q->timeline = options->timeline;
  q->time = options->time;
  q->count = count;
  if (count) {
    memcpy(q->topics, topics, count * sizeof *topics);
  }
  *out = q;
  return TAPE_OK;
}

static bool selected(const tape_query* const q, const tape_topic_id topic) {
  if (!q->count) {
    return true;
  }
  for (size_t i = 0; i < q->count; ++i) {
    if (q->topics[i] == topic) {
      return true;
    }
  }
  return false;
}

static bool overlaps(
    const tape_query* const q,
    const tape_time_range publish,
    const tape_time_range source) {
  const tape_time_range bounds = q->timeline == TAPE_PUBLISH_TIME ? publish : source;
  return bounds.min <= q->time.max && q->time.min <= bounds.max;
}

static tape_status next_entry(tape_query* const q) {
  const tape_index* const index = &q->reader->index;
  while (q->next_chunk < index->chunk_count) {
    const tape_chunk_descriptor* const chunk = &index->chunks[q->next_chunk++];
    if (selected(q, chunk->topic_id) && overlaps(q, chunk->publish, chunk->source)) {
      q->entry = *chunk;
      return TAPE_OK;
    }
  }
  return TAPE_EOF;
}

static tape_status read_chunk(tape_query* const q) {
  tape_status status = next_entry(q);
  if (status != TAPE_OK) {
    return status;
  }
  const tape_input* const input = &q->reader->source.data;
  const uint64_t offset = q->entry.offset;
  const uint64_t length = q->entry.length;
  if (length > SIZE_MAX
      || (length > sizeof(data_chunk_header)
          && length - sizeof(data_chunk_header) > q->data.max_body_size)) {
    return TAPE_TOO_LARGE;
  }
  if (offset > input->size || length > input->size - offset) {
    return TAPE_CORRUPTED;
  }
  if (!reserve_bytes(&q->data.stored, (size_t)length)) {
    return TAPE_NO_MEMORY;
  }
  uint8_t* const bytes = q->data.stored.data;
  status = read_at(input, offset, bytes, (size_t)length);
  if (status != TAPE_OK) {
    return status;
  }
  tape_chunk chunk;
  status =
      tape_data_read_range(&q->data, &q->entry, (tape_bytes_view){bytes, (size_t)length}, &chunk);
  if (status == TAPE_OK) {
    q->messages = chunk.body;
  }
  return status;
}

tape_status tape_query_next(tape_query* const q, tape_message* const out) {
  if (!q || !out) {
    return TAPE_INVALID;
  }
  while (q->status == TAPE_OK) {
    if (!q->messages.size) {
      q->status = read_chunk(q);
      if (q->status != TAPE_OK) {
        break;
      }
    }
    tape_message m;
    q->status = tape_message_next(&q->messages, &m);
    if (q->status != TAPE_OK) {
      break;
    }
    const tape_timestamp ts = q->timeline == TAPE_PUBLISH_TIME ? m.publish_ts : m.source_ts;
    if (ts >= q->time.min && ts <= q->time.max) {
      m.topic_id = q->entry.topic_id;
      *out = m;
      return TAPE_OK;
    }
  }
  return q->status;
}

void tape_query_close(tape_query* const q) {
  if (!q) {
    return;
  }
  tape_data_reader_close(&q->data);
  free(q);
}
