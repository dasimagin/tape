#include "core/src/query.h"
#include "core/src/reader.h"

#include <stdlib.h>
#include <string.h>

static bool valid_timeline(const tape_timeline timeline) {
  switch (timeline) {
    case TAPE_PUBLISH_TIME:
    case TAPE_SOURCE_TIME:
      return true;
  }
  return false;
}

static tape_time_range chunk_range(
    const tape_chunk_descriptor* const chunk,
    const tape_timeline timeline) {
  switch (timeline) {
    case TAPE_PUBLISH_TIME:
      return chunk->publish;
    case TAPE_SOURCE_TIME:
      return chunk->source;
  }
  __builtin_unreachable();
}

static tape_timestamp message_time(
    const data_message_header* const header,
    const tape_timeline timeline) {
  switch (timeline) {
    case TAPE_PUBLISH_TIME:
      return header->publish_ts;
    case TAPE_SOURCE_TIME:
      return header->source_ts;
  }
  __builtin_unreachable();
}

// Find the first chunk that ends at or after the time. Return the chunk count if there is none.
static size_t find_chunk(
    const tape_topic_chunks* const topic,
    const tape_timeline timeline,
    const tape_timestamp time) {
  size_t first = 0;
  size_t last = topic->count;
  while (first < last) {
    const size_t middle = first + (last - first) / 2;
    if (chunk_range(&topic->chunks[middle], timeline).max < time) {
      first = middle + 1;
    } else {
      last = middle;
    }
  }
  return first;
}

tape_status tape_reader_query(
    tape_reader* const reader,
    const tape_query_options* const options,
    tape_query** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!reader
      || !options
      || !valid_topics(reader, options->topics, options->topic_count)
      || !valid_timeline(options->timeline)
      || options->time.min > options->time.max) {
    return TAPE_INVALID;
  }
  const size_t topic_count = reader->index.topic_count;
  tape_query* const query = calloc(1, sizeof(*query) + topic_count * sizeof(query->cursors[0]));
  if (!query) {
    return TAPE_NO_MEMORY;
  }
  query->reader = reader;
  query->timeline = options->timeline;
  query->time = options->time;
  for (size_t i = 0; i < topic_count; ++i) {
    if (!has_topic(options->topics, options->topic_count, (tape_topic_id)i)) {
      continue;
    }
    const tape_topic_chunks* const topic = &reader->index.topics[i];
    const size_t first = find_chunk(topic, query->timeline, query->time.min);
    if (first == topic->count) {
      continue;
    }
    const tape_timestamp start = chunk_range(&topic->chunks[first], query->timeline).min;
    if (start > query->time.max) {
      continue;
    }
    const size_t index = query->cursor_count++;
    query->cursors[index] = (tape_topic_cursor){
        .topic = topic,
        .current_chunk = first,
        .time = start,
    };
    if (!tape_heap_push(&query->heap, (tape_heap_item){start, index})) {
      tape_query_close(query);
      return TAPE_NO_MEMORY;
    }
  }
  *out = query;
  return TAPE_OK;
}

static void leave_chunk(tape_query* const query, tape_topic_cursor* const cursor) {
  if (cursor->chunk) {
    tape_chunk_cache_release(&query->reader->cache, cursor->chunk);
    cursor->chunk = nullptr;
  }
}

static tape_status open_chunk(tape_query* const query, tape_topic_cursor* const cursor) {
  tape_reader* const reader = query->reader;
  const tape_chunk_descriptor* const descriptor = &cursor->topic->chunks[cursor->current_chunk];
  const tape_status status = tape_chunk_cache_get(
      &reader->cache,
      &reader->source.data,
      descriptor,
      reader->meta.topics[descriptor->topic_id].compression,
      reader->options.max_chunk_bytes,
      &cursor->chunk);
  if (status != TAPE_OK) {
    return status;
  }
  const tape_bytes_view messages = cursor->chunk->chunk.messages;
  cursor->current = messages.data;
  cursor->end = messages.data + messages.size;
  return TAPE_OK;
}

// Read the header of the next message and check that the payload fits the chunk.
static tape_status read_header(
    const tape_topic_cursor* const cursor,
    data_message_header* const out) {
  const size_t left = (size_t)(cursor->end - cursor->current);
  if (left < sizeof(*out)) {
    return TAPE_CORRUPTED;
  }
  memcpy(out, cursor->current, sizeof(*out));
  return out->size > left - sizeof(*out) ? TAPE_CORRUPTED : TAPE_OK;
}

// Find the time of the next message. After the last message of a chunk, leave it and take the time
// from the index, so that the next chunk is not read yet.
// Return TAPE_EOF if the topic has no more messages for the query.
static tape_status advance(tape_query* const query, tape_topic_cursor* const cursor) {
  if (cursor->current == cursor->end) {
    leave_chunk(query, cursor);
    ++cursor->current_chunk;
    if (cursor->current_chunk == cursor->topic->count) {
      return TAPE_EOF;
    }
    const tape_chunk_descriptor* const next = &cursor->topic->chunks[cursor->current_chunk];
    cursor->time = chunk_range(next, query->timeline).min;
  } else {
    data_message_header header;
    const tape_status status = read_header(cursor, &header);
    if (status != TAPE_OK) {
      return status;
    }
    cursor->time = message_time(&header, query->timeline);
  }
  if (cursor->time > query->time.max) {
    leave_chunk(query, cursor);
    return TAPE_EOF;
  }
  return TAPE_OK;
}

// Read the message at the cursor and step over it.
static tape_status read_message(
    tape_query* const query,
    tape_topic_cursor* const cursor,
    tape_message* const out) {
  if (!cursor->chunk) {
    const tape_status status = open_chunk(query, cursor);
    if (status != TAPE_OK) {
      return status;
    }
  }
  data_message_header header;
  const tape_status status = read_header(cursor, &header);
  if (status != TAPE_OK) {
    return status;
  }
  const size_t size = (size_t)header.size;
  *out = (tape_message){
      .topic_id = cursor->topic->chunks[cursor->current_chunk].topic_id,
      .publish_ts = header.publish_ts,
      .source_ts = header.source_ts,
      .payload = {cursor->current + sizeof(header), size},
  };
  cursor->current += sizeof(header) + size;
  return TAPE_OK;
}

// Advance the first cursor and restore the heap.
static tape_status advance_first(tape_query* const query) {
  const size_t index = query->heap.items[0].value;
  tape_topic_cursor* const cursor = &query->cursors[index];
  const tape_status status = advance(query, cursor);
  if (status == TAPE_EOF) {
    tape_heap_pop(&query->heap);
    return TAPE_OK;
  }
  if (status == TAPE_OK) {
    tape_heap_replace(&query->heap, (tape_heap_item){cursor->time, index});
  }
  return status;
}

tape_status tape_query_next(tape_query* const query, tape_message* const out) {
  if (!query || !out) {
    return TAPE_INVALID;
  }
  while (query->status == TAPE_OK) {
    // Advance only now, because the caller could still use the previous payload.
    if (query->returned) {
      query->returned = false;
      query->status = advance_first(query);
      continue;
    }
    if (!query->heap.size) {
      query->status = TAPE_EOF;
      break;
    }
    tape_topic_cursor* const cursor = &query->cursors[query->heap.items[0].value];
    tape_message message;
    query->status = read_message(query, cursor, &message);
    if (query->status != TAPE_OK) {
      break;
    }
    query->returned = true;
    // The first chunk of a topic may start before the range.
    if (cursor->time >= query->time.min) {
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
  for (size_t i = 0; i < query->cursor_count; ++i) {
    leave_chunk(query, &query->cursors[i]);
  }
  tape_heap_free(&query->heap);
  free(query);
}
