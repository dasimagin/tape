#include "core/src/data.h"
#include "core/src/meta_internal.h"
#include <tape/tape.h>

#include <stdlib.h>
#include <string.h>

struct tape_reader {
  const tape_meta *meta;
  tape_index_reader index;
  tape_bytes_view data;
  size_t limit;
};

struct tape_query {
  tape_index_reader index;
  size_t segment;
  size_t index_size;
  size_t covered;
  tape_data_reader data;
  tape_timeline timeline;
  tape_time_range time;
  tape_bytes_view messages;
  tape_chunk_descriptor entry;
  tape_status status;
  bool all;
  size_t count;
  tape_topic_id topics[];
};

tape_status tape_reader_open(tape_bytes_view meta, tape_bytes_view index,
                             tape_bytes_view data, size_t limit,
                             tape_reader **out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  tape_reader *r = calloc(1, sizeof *r);
  if (!r) {
    return TAPE_NO_MEMORY;
  }
  tape_status status = tape_meta_read_buffer_prefix(meta, &r->meta);
  if (status == TAPE_OK) {
    status = tape_index_read_buffer(index, &r->index);
  }
  if (status == TAPE_OK &&
      memcmp(r->meta->uuid.bytes, r->index.uuid.bytes, sizeof(tape_uuid))) {
    status = TAPE_INVALID;
  }
  if (status == TAPE_OK) {
    tape_data_reader check;
    status = tape_data_read_buffer(r->meta, data, limit, &check);
    if (status == TAPE_OK) {
      tape_data_reader_close(&check);
    }
  }
  if (status != TAPE_OK) {
    tape_reader_close(r);
    return status;
  }
  r->data = data;
  r->limit = limit;
  *out = r;
  return TAPE_OK;
}

tape_uuid tape_reader_uuid(const tape_reader *r) {
  return r ? r->meta->uuid : (tape_uuid){};
}

tape_topic_view tape_reader_topics(const tape_reader *r) {
  if (!r) {
    return (tape_topic_view){};
  }
  return (tape_topic_view){r->meta->topics, r->meta->topic_count};
}

tape_type_view tape_reader_types(const tape_reader *r) {
  if (!r) {
    return (tape_type_view){};
  }
  return (tape_type_view){r->meta->types, r->meta->type_count};
}

bool tape_reader_finished(const tape_reader *r) {
  if (!r) {
    return false;
  }
  tape_bytes_view entries = r->index.remaining;
  if (!entries.size || entries.size % TAPE_INDEX_ENTRY_SIZE) {
    return false;
  }
  tape_bytes_view last = {entries.data + entries.size - TAPE_INDEX_ENTRY_SIZE,
                          TAPE_INDEX_ENTRY_SIZE};
  tape_chunk_descriptor unused;
  return tape_index_decode_entry(last, &unused) == TAPE_STOP;
}

void tape_reader_close(tape_reader *r) {
  if (!r) {
    return;
  }
  tape_meta_free(r->meta);
  free(r);
}

tape_status tape_reader_query(const tape_reader *r, const tape_topic_id *topics,
                              size_t count, tape_timeline timeline,
                              tape_time_range time, tape_query **out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!r || (!topics && count) || time.min > time.max ||
      (timeline != TAPE_PUBLISH_TIME && timeline != TAPE_SOURCE_TIME)) {
    return TAPE_INVALID;
  }
  if (count > (SIZE_MAX - sizeof(tape_query)) / sizeof *topics) {
    return TAPE_OVERFLOW;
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
  tape_query *q = calloc(1, sizeof *q + count * sizeof *topics);
  if (!q) {
    return TAPE_NO_MEMORY;
  }
  tape_status status =
      tape_data_read_buffer(r->meta, r->data, r->limit, &q->data);
  if (status != TAPE_OK) {
    free(q);
    return status;
  }
  q->index = r->index;
  q->index_size = sizeof(tape_uuid) + q->index.remaining.size;
  // A gap is safe to skip only within every selected topic's prefix.
  q->covered = count ? q->index_size : sizeof(tape_uuid);
  for (size_t i = 0; i < count && q->covered > sizeof(tape_uuid); ++i) {
    uint64_t end = covered_end(r->meta, topics[i], q->index_size);
    if (end < q->covered) {
      q->covered = (size_t)end;
    }
  }
  q->timeline = timeline;
  q->time = time;
  q->all = !topics;
  q->count = count;
  if (count) {
    memcpy(q->topics, topics, count * sizeof *topics);
  }
  if (topics && !count) {
    q->status = TAPE_EOF;
  }
  *out = q;
  return TAPE_OK;
}

tape_status tape_reader_resume(const tape_reader *r, const tape_query *prev,
                               tape_query **out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!r || !prev || prev->status != TAPE_EOF ||
      memcmp(r->index.uuid.bytes, prev->index.uuid.bytes, sizeof(tape_uuid)) ||
      r->index.remaining.size < prev->index_size - sizeof(tape_uuid)) {
    return TAPE_INVALID;
  }
  size_t offset =
      prev->index_size - prev->index.remaining.size - sizeof(tape_uuid);
  tape_status status =
      tape_reader_query(r, prev->all ? nullptr : prev->topics, prev->count,
                        prev->timeline, prev->time, out);
  if (status != TAPE_OK) {
    return status;
  }
  tape_query *q = *out;
  q->index.remaining.data += offset;
  q->index.remaining.size -= offset;
  q->index.data_end = prev->index.data_end;
  q->segment = prev->segment;
  return TAPE_OK;
}

static bool selected(const tape_query *q, tape_topic_id topic) {
  if (q->all) {
    return true;
  }
  for (size_t i = 0; i < q->count; ++i) {
    if (q->topics[i] == topic) {
      return true;
    }
  }
  return false;
}

static bool overlaps(const tape_query *q, tape_time_range publish,
                     tape_time_range source) {
  tape_time_range bounds = q->timeline == TAPE_PUBLISH_TIME ? publish : source;
  return bounds.min <= q->time.max && q->time.min <= bounds.max;
}

// Never skip the unsegmented tail, even for a query on an earlier time.
static void skip_segments(tape_query *q) {
  const tape_meta *meta = q->data.meta;
  tape_bytes_view *remaining = &q->index.remaining;
  while (q->segment < meta->index_segment_count) {
    const tape_index_segment *s = &meta->index_segments[q->segment];
    size_t offset = q->index_size - remaining->size;
    uint64_t end = s->offset + s->length;
    if (end <= offset) {
      ++q->segment;
      continue;
    }
    if (end > q->index_size) {
      return;
    }
    if (s->offset > offset) {
      if (s->offset > q->covered) {
        return;
      }
      size_t gap = (size_t)s->offset - offset;
      remaining->data += gap;
      remaining->size -= gap;
      offset += gap;
    }
    // Keep the cursor on a matching segment until all its entries are read.
    if (selected(q, s->topic_id) && overlaps(q, s->publish, s->source)) {
      return;
    }
    size_t skip = (size_t)end - offset;
    remaining->data += skip;
    remaining->size -= skip;
    ++q->segment;
  }
}

static tape_status next_entry(tape_query *q) {
  while (true) {
    skip_segments(q);
    tape_chunk_descriptor entry;
    tape_bytes_view before = q->index.remaining;
    tape_status status = tape_index_next_prefix(&q->index, &entry);
    // Retry a torn final entry on the next snapshot.
    if (status == TAPE_EOF) {
      q->index.remaining = before;
    }
    if (status == TAPE_STOP) {
      return TAPE_EOF;
    }
    if (status != TAPE_OK) {
      return status;
    }
    if (!selected(q, entry.topic_id) ||
        !overlaps(q, entry.publish, entry.source)) {
      continue;
    }
    q->entry = entry;
    return TAPE_OK;
  }
}

tape_status tape_query_range(tape_query *q, uint64_t *offset, size_t *length) {
  if (!q || !offset || !length || q->messages.size) {
    return TAPE_INVALID;
  }
  if (q->status != TAPE_OK) {
    return q->status;
  }
  if (!q->entry.length) {
    q->status = next_entry(q);
  }
  if (q->status != TAPE_OK) {
    return q->status;
  }
  if (q->entry.length > SIZE_MAX ||
      (q->entry.length > TAPE_CHUNK_HEADER_SIZE &&
       q->entry.length - TAPE_CHUNK_HEADER_SIZE > q->data.max_body_size)) {
    return q->status = TAPE_NO_SPACE;
  }
  *offset = q->entry.offset;
  *length = (size_t)q->entry.length;
  return TAPE_OK;
}

tape_status tape_query_supply(tape_query *q, tape_bytes_view bytes) {
  if (!q || !q->entry.length || q->messages.size) {
    return TAPE_INVALID;
  }
  if (q->status != TAPE_OK) {
    return q->status;
  }
  tape_chunk chunk;
  q->status = tape_data_read_range(&q->data, &q->entry, bytes, &chunk);
  if (q->status == TAPE_OK) {
    q->messages = chunk.body;
  }
  return q->status;
}

tape_status tape_query_message(tape_query *q, tape_topic_id *topic,
                               tape_message *message) {
  if (!q || !topic || !message) {
    return TAPE_INVALID;
  }
  if (q->status != TAPE_OK) {
    return q->status;
  }
  while (q->messages.size) {
    tape_message m;
    q->status = tape_message_next(&q->messages, &m);
    if (q->status != TAPE_OK) {
      return q->status;
    }
    uint64_t ts = q->timeline == TAPE_PUBLISH_TIME ? m.publish_ts : m.source_ts;
    if (ts >= q->time.min && ts <= q->time.max) {
      *topic = q->entry.topic_id;
      *message = m;
      return TAPE_OK;
    }
  }
  q->entry.length = 0;
  return TAPE_EOF;
}

tape_status tape_query_next(tape_query *q, tape_topic_id *topic,
                            tape_message *message) {
  if (!q || !topic || !message) {
    return TAPE_INVALID;
  }
  while (true) {
    if (q->status != TAPE_OK) {
      return q->status;
    }
    if (!q->messages.size) {
      q->status = next_entry(q);
      if (q->status != TAPE_OK) {
        return q->status;
      }
      tape_chunk chunk;
      q->status = tape_data_read_indexed(&q->data, &q->entry, &chunk);
      if (q->status != TAPE_OK) {
        return q->status;
      }
      q->messages = chunk.body;
    }
    tape_status status = tape_query_message(q, topic, message);
    if (status != TAPE_EOF) {
      return status;
    }
  }
}

void tape_query_close(tape_query *q) {
  if (!q) {
    return;
  }
  tape_data_reader_close(&q->data);
  free(q);
}
