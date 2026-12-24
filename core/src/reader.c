#include "core/src/data.h"
#include "core/src/header.h"
#include "core/src/meta_internal.h"
#include <tape/core.h>

#include <stdlib.h>
#include <string.h>

struct tape_reader {
  const tape_meta* meta;
  uint8_t* meta_bytes;
  tape_source source;
  tape_reader_options options;
};

struct tape_query {
  const tape_reader* reader;
  tape_index_reader index;
  uint64_t index_offset;
  uint64_t covered;
  size_t segment;
  uint8_t block[256 * TAPE_INDEX_ENTRY_SIZE];
  tape_data_reader data;
  tape_timeline timeline;
  tape_time_range time;
  tape_bytes_view messages;
  tape_chunk_descriptor entry;
  tape_status status;
  size_t count;
  tape_topic_id topics[];
};

static tape_status read_at(
    const tape_input* const input,
    uint64_t offset,
    uint8_t* data,
    size_t size) {
  if (offset > input->size || size > input->size - offset) {
    return TAPE_CORRUPTED;
  }
  while (size) {
    const tape_ssize n = input->read(input->context, offset, data, size);
    if (n < 0 || (uint64_t)n > size) {
      return TAPE_IO_ERROR;
    }
    if (!n) {
      return TAPE_CORRUPTED;
    }
    data += n;
    offset += (uint64_t)n;
    size -= (size_t)n;
  }
  return TAPE_OK;
}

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
  if (source->meta.size < sizeof(file_header)) {
    return TAPE_CORRUPTED;
  }
  if (source->meta.size > SIZE_MAX) {
    return TAPE_TOO_LARGE;
  }
  tape_reader* const r = calloc(1, sizeof *r);
  if (!r) {
    return TAPE_NO_MEMORY;
  }
  r->source = *source;
  r->options = options ? *options : (tape_reader_options){.max_chunk_bytes = 256 << 20};
  const size_t size = (size_t)source->meta.size;
  r->meta_bytes = malloc(size);
  if (!r->meta_bytes) {
    tape_reader_close(r);
    return TAPE_NO_MEMORY;
  }
  tape_status status = read_at(&r->source.meta, 0, r->meta_bytes, size);
  if (status == TAPE_OK) {
    status = tape_meta_read_buffer((tape_bytes_view){r->meta_bytes, size}, &r->meta);
  }
  if (status == TAPE_OK) {
    status = check_header(&r->source.index, INDEX_MAGIC, r->meta->uuid);
  }
  if (status == TAPE_OK) {
    status = check_header(&r->source.data, DATA_MAGIC, r->meta->uuid);
  }
  if (status == TAPE_OK && (r->source.index.size - sizeof(file_header)) % TAPE_INDEX_ENTRY_SIZE) {
    status = TAPE_CORRUPTED;
  }
  if (status != TAPE_OK) {
    tape_reader_close(r);
    return status;
  }
  *out = r;
  return TAPE_OK;
}

tape_uuid tape_reader_uuid(const tape_reader* const r) { return r ? r->meta->uuid : (tape_uuid){}; }

tape_topic_view tape_reader_topics(const tape_reader* const r) {
  if (!r) {
    return (tape_topic_view){};
  }
  return (tape_topic_view){r->meta->topics, r->meta->topic_count};
}

tape_type_view tape_reader_types(const tape_reader* const r) {
  if (!r) {
    return (tape_type_view){};
  }
  return (tape_type_view){r->meta->types, r->meta->type_count};
}

void tape_reader_close(tape_reader* const r) {
  if (!r) {
    return;
  }
  tape_meta_free(r->meta);
  free(r->meta_bytes);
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
  if (!r || !options || (!options->topics && options->topic_count) ||
      options->time.min > options->time.max ||
      (options->timeline != TAPE_PUBLISH_TIME && options->timeline != TAPE_SOURCE_TIME) ||
      options->include_previous) {
    return TAPE_INVALID;
  }
  const tape_topic_id* const topics = options->topics;
  const size_t count = options->topic_count;
  if (count > (SIZE_MAX - sizeof(tape_query)) / sizeof *topics) {
    return TAPE_INVALID;
  }
  for (size_t i = 0; i < count; ++i) {
    size_t j = 0;
    while (j < r->meta->topic_count && topics[i] != r->meta->topics[j].id) {
      ++j;
    }
    if (j == r->meta->topic_count) {
      return TAPE_INVALID;
    }
  }
  tape_query* const q = calloc(1, sizeof *q + count * sizeof *topics);
  if (!q) {
    return TAPE_NO_MEMORY;
  }
  q->reader = r;
  q->data.meta = r->meta;
  q->data.max_body_size = r->options.max_chunk_bytes;
  q->index.data_end = sizeof(file_header);
  q->index_offset = sizeof(file_header);
  // A gap is safe to skip only within every selected topic's prefix.
  q->covered = count ? r->source.index.size : sizeof(file_header);
  for (size_t i = 0; i < count && q->covered > sizeof(file_header); ++i) {
    const uint64_t end = covered_end(r->meta, topics[i], r->source.index.size);
    if (end < q->covered) {
      q->covered = end;
    }
  }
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

// Stop at segment boundaries so a query never fetches a skipped segment.
static tape_status read_index_block(tape_query* const q) {
  const tape_meta* const meta = q->data.meta;
  const tape_input* const input = &q->reader->source.index;
  uint64_t offset = q->index_offset;
  uint64_t end = input->size;
  while (q->segment < meta->index_segment_count) {
    const tape_index_segment* const s = &meta->index_segments[q->segment];
    const uint64_t segment_end = s->offset + s->length;
    if (segment_end <= offset) {
      ++q->segment;
      continue;
    }
    if (segment_end > input->size) {
      break;
    }
    if (offset < s->offset && s->offset > q->covered) {
      // Inspect the gap before a segment outside the covered prefix.
      end = s->offset;
      break;
    }
    if (selected(q, s->topic_id) && overlaps(q, s->publish, s->source)) {
      if (offset < s->offset) {
        offset = s->offset;
      }
      end = segment_end;
      break;
    }
    offset = segment_end;
    ++q->segment;
  }
  if (offset == end) {
    return TAPE_EOF;
  }
  const size_t size = end - offset < sizeof q->block ? (size_t)(end - offset) : sizeof q->block;
  const tape_status status = read_at(input, offset, q->block, size);
  if (status == TAPE_OK) {
    q->index.remaining = (tape_bytes_view){q->block, size};
    q->index_offset = offset + size;
  }
  return status;
}

static tape_status next_entry(tape_query* const q) {
  while (true) {
    if (!q->index.remaining.size) {
      const tape_status status = read_index_block(q);
      if (status != TAPE_OK) {
        return status;
      }
    }
    tape_chunk_descriptor entry;
    const tape_status status = tape_index_next(&q->index, &entry);
    if (status != TAPE_OK) {
      return status;
    }
    if (!selected(q, entry.topic_id) || !overlaps(q, entry.publish, entry.source)) {
      continue;
    }
    q->entry = entry;
    return TAPE_OK;
  }
}

static tape_status read_chunk(tape_query* const q) {
  tape_status status = next_entry(q);
  if (status != TAPE_OK) {
    return status;
  }
  const tape_input* const input = &q->reader->source.data;
  const uint64_t offset = q->entry.offset;
  const uint64_t length = q->entry.length;
  if (length > SIZE_MAX || (length > TAPE_CHUNK_HEADER_SIZE &&
                            length - TAPE_CHUNK_HEADER_SIZE > q->data.max_body_size)) {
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
