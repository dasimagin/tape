#include "core/src/data/reader.h"
#include "core/src/array.h"
#include "core/src/compress.h"

#include <stdlib.h>
#include <string.h>

// Messages with equal times keep their write order.
static int compare_messages(const void* const a, const void* const b) {
  const tape_timed_message_ptr* const x = a;
  const tape_timed_message_ptr* const y = b;
  if (x->time != y->time) {
    return x->time < y->time ? -1 : 1;
  }
  return (x->data > y->data) - (x->data < y->data);
}

static tape_status find_messages(
    const tape_bytes_view body,
    const uint64_t message_count,
    const tape_timeline timeline,
    const tape_time_range range,
    tape_chunk* const chunk) {
  if (!message_count || message_count > body.size / sizeof(data_message_header)) {
    return TAPE_CORRUPTED;
  }
  tape_timed_message_ptr* const messages =
      realloc_array(chunk->messages, (size_t)message_count, sizeof(*messages));
  if (!messages) {
    return TAPE_NO_MEMORY;
  }
  chunk->messages = messages;

  const uint8_t* data = body.data;
  const uint8_t* const end = data + body.size;
  size_t count = 0;
  bool sorted = true;
  for (uint64_t i = 0; i < message_count; ++i) {
    const size_t left = (size_t)(end - data);
    data_message_header header;
    if (left < sizeof(header)) {
      return TAPE_CORRUPTED;
    }
    memcpy(&header, data, sizeof(header));
    if (header.size > left - sizeof(header)) {
      return TAPE_CORRUPTED;
    }
    const tape_timestamp time =
        timeline == TAPE_PUBLISH_TIME ? header.publish_ts : header.source_ts;
    if (range.min <= time && time <= range.max) {
      if (count && time < messages[count - 1].time) {
        sorted = false;
      }
      messages[count++] = (tape_timed_message_ptr){time, data};
    }
    data += sizeof(header) + (size_t)header.size;
  }
  if (data != end) {
    return TAPE_CORRUPTED;
  }
  if (!sorted) {
    qsort(messages, count, sizeof(*messages), compare_messages);
  }
  chunk->count = count;
  return TAPE_OK;
}

tape_status tape_chunk_read(
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    const tape_timeline timeline,
    const tape_time_range time,
    tape_chunk* const chunk) {
  chunk->count = 0;
  chunk->current = 0;

  data_chunk_header header;
  if (descriptor->length < sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  if (descriptor->length - sizeof(header) > max_chunk_bytes) {
    return TAPE_TOO_LARGE;
  }
  const size_t size = (size_t)descriptor->length;
  if (!tape_buffer_reserve(&chunk->compressed, size)) {
    return TAPE_NO_MEMORY;
  }
  tape_status status = tape_read_at(input, descriptor->offset, chunk->compressed.data, size);
  if (status != TAPE_OK) {
    return status;
  }
  chunk->compressed.size = size;

  memcpy(&header, chunk->compressed.data, sizeof(header));
  const tape_bytes_view body = {chunk->compressed.data + sizeof(header), size - sizeof(header)};
  if (header.topic_id != descriptor->topic_id || header.compressed_size != body.size) {
    return TAPE_CORRUPTED;
  }
  if (header.uncompressed_size > max_chunk_bytes) {
    return TAPE_TOO_LARGE;
  }
  chunk->topic_id = header.topic_id;
  tape_bytes_view messages;
  status = tape_uncompress(
      compression,
      body,
      (size_t)header.uncompressed_size,
      &chunk->uncompressed,
      &messages);
  if (status != TAPE_OK) {
    return status;
  }
  return find_messages(messages, descriptor->message_count, timeline, time, chunk);
}

tape_status tape_chunk_next(tape_chunk* const chunk, tape_message* const out) {
  if (chunk->current == chunk->count) {
    return TAPE_EOF;
  }
  const uint8_t* const data = chunk->messages[chunk->current++].data;
  data_message_header header;
  memcpy(&header, data, sizeof(header));
  *out = (tape_message){
      .topic_id = chunk->topic_id,
      .publish_ts = header.publish_ts,
      .source_ts = header.source_ts,
      .payload = {data + sizeof(header), (size_t)header.size},
  };
  return TAPE_OK;
}

void tape_chunk_free(tape_chunk* const chunk) {
  free(chunk->messages);
  tape_buffer_free(&chunk->compressed);
  tape_buffer_free(&chunk->uncompressed);
  *chunk = (tape_chunk){};
}
