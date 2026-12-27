#include "core/src/query.h"
#include "core/src/index/reader.h"
#include "core/src/meta/reader.h"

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
// To include the previous message, find the last chunk that starts before the time instead.
// Return the first chunk if there is none.
static size_t find_chunk(
    const tape_topic_chunks* const topic,
    const tape_timeline timeline,
    const tape_timestamp time,
    const bool include_previous) {
  size_t first = 0;
  size_t last = topic->count;
  while (first < last) {
    const size_t middle = first + (last - first) / 2;
    const tape_time_range range = chunk_range(&topic->chunks[middle], timeline);
    if ((include_previous ? range.min : range.max) < time) {
      first = middle + 1;
    } else {
      last = middle;
    }
  }
  return include_previous && first ? first - 1 : first;
}

tape_status tape_query_open(
    const tape_meta_reader* const meta,
    const tape_index_reader* const index,
    tape_chunk_cache* const cache,
    const tape_query_options* const options,
    tape_query** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!meta || !index || !cache || !options) {
    return TAPE_INVALID;
  }
  const tape_index* const chunks = &index->index;
  const size_t topic_count = chunks->topic_count;
  if (topic_count != meta->meta.topic_count
      || !valid_topics(chunks, options->topics, options->topic_count)
      || !valid_timeline(options->timeline)
      || options->time.min > options->time.max) {
    return TAPE_INVALID;
  }
  tape_query* const query = calloc(1, sizeof(*query) + topic_count * sizeof(query->cursors[0]));
  if (!query) {
    return TAPE_NO_MEMORY;
  }
  query->meta = &meta->meta;
  query->cache = cache;
  query->timeline = options->timeline;
  query->time = options->time;
  query->include_previous = options->include_previous;
  query->max_chunk_bytes = options->max_chunk_bytes;
  for (size_t i = 0; i < topic_count; ++i) {
    if (!has_topic(options->topics, options->topic_count, (tape_topic_id)i)) {
      continue;
    }
    const tape_topic_chunks* const topic = &chunks->topics[i];
    const size_t first =
        find_chunk(topic, query->timeline, query->time.min, query->include_previous);
    if (first == topic->count) {
      continue;
    }
    const tape_timestamp start = chunk_range(&topic->chunks[first], query->timeline).min;
    if (start > query->time.max) {
      continue;
    }
    const size_t cursor = query->cursor_count++;
    query->cursors[cursor] = (tape_topic_cursor){
        .topic = topic,
        .current_chunk = first,
        .time = start,
    };
    if (!tape_heap_push(&query->heap, (tape_heap_item){start, cursor})) {
      tape_query_close(query);
      return TAPE_NO_MEMORY;
    }
  }
  *out = query;
  return TAPE_OK;
}

static void enter_chunk(tape_topic_cursor* const cursor, tape_cached_chunk* const chunk) {
  const tape_bytes_view messages = chunk->chunk.messages;
  cursor->chunk = chunk;
  cursor->current = messages.data;
  cursor->end = messages.data + messages.size;
}

static void leave_chunk(tape_query* const query, tape_topic_cursor* const cursor) {
  if (cursor->chunk) {
    tape_chunk_cache_release(query->cache, cursor->chunk);
    cursor->chunk = nullptr;
  }
}

// Enter the current chunk if it is in the cache. Otherwise, return TAPE_NEED_CHUNK and its place
// in data.
static tape_status find_cached(
    const tape_query* const query,
    tape_topic_cursor* const cursor,
    tape_byte_range* const needed) {
  const tape_chunk_descriptor* const descriptor = &cursor->topic->chunks[cursor->current_chunk];
  tape_cached_chunk* const chunk = tape_chunk_cache_find(query->cache, descriptor->offset);
  if (chunk) {
    enter_chunk(cursor, chunk);
    return TAPE_OK;
  }
  if (descriptor->length < sizeof(data_chunk_header)) {
    return TAPE_CORRUPTED;
  }
  if (descriptor->length > SIZE_MAX
      || descriptor->length - sizeof(data_chunk_header) > query->max_chunk_bytes) {
    return TAPE_TOO_LARGE;
  }
  *needed = (tape_byte_range){descriptor->offset, (size_t)descriptor->length};
  return TAPE_NEED_CHUNK;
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
// from the index, so that the next chunk is not needed yet.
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
static tape_status read_message(tape_topic_cursor* const cursor, tape_message* const out) {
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

// Check that the query returns the message that was just read.
static bool is_selected(const tape_query* const query, const tape_topic_cursor* const cursor) {
  if (cursor->time >= query->time.min) {
    return true;
  }
  // The first chunk of a topic may start before the range.
  if (!query->include_previous) {
    return false;
  }
  // The first chunk is the last one that starts before the range.
  if (cursor->current == cursor->end) {
    return true;
  }
  data_message_header next;
  // The next advance reports the error.
  if (read_header(cursor, &next) != TAPE_OK) {
    return false;
  }
  return message_time(&next, query->timeline) >= query->time.min;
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

tape_status tape_query_next(
    tape_query* const query,
    tape_message* const message,
    tape_byte_range* const needed) {
  if (!query || !message || !needed) {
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
    if (!cursor->chunk) {
      const tape_status status = find_cached(query, cursor, needed);
      if (status == TAPE_NEED_CHUNK) {
        return status;
      }
      query->status = status;
      continue;
    }
    tape_message next;
    query->status = read_message(cursor, &next);
    if (query->status != TAPE_OK) {
      break;
    }
    query->returned = true;
    if (is_selected(query, cursor)) {
      *message = next;
      return TAPE_OK;
    }
  }
  return query->status;
}

tape_status tape_query_add_chunk(tape_query* const query, const tape_bytes_view bytes) {
  if (!query || (bytes.size && !bytes.data)) {
    return TAPE_INVALID;
  }
  if (query->status != TAPE_OK) {
    return query->status;
  }
  if (query->returned || !query->heap.size) {
    return TAPE_INVALID;
  }
  tape_topic_cursor* const cursor = &query->cursors[query->heap.items[0].value];
  if (cursor->chunk) {
    return TAPE_INVALID;
  }
  const tape_chunk_descriptor* const descriptor = &cursor->topic->chunks[cursor->current_chunk];
  // Another query could have added the chunk after this one asked for it.
  tape_cached_chunk* chunk = tape_chunk_cache_find(query->cache, descriptor->offset);
  if (!chunk) {
    query->status = tape_chunk_cache_add(
        query->cache,
        bytes,
        descriptor,
        query->meta->topics[descriptor->topic_id].compression,
        query->max_chunk_bytes,
        &chunk);
    if (query->status != TAPE_OK) {
      return query->status;
    }
  }
  enter_chunk(cursor, chunk);
  return TAPE_OK;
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
