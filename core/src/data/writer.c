#include "core/src/data/writer.h"

#include <stdlib.h>
#include <string.h>

static bool reserve(tape_chunk_buffer* const buffer, const size_t size) {
  if (size <= buffer->capacity) {
    return true;
  }
  size_t capacity = buffer->capacity ? 2 * buffer->capacity : MIN_CHUNK_CAPACITY;
  if (capacity < size) {
    capacity = size;
  }
  uint8_t* const data = realloc(buffer->data, capacity);
  if (!data) {
    return false;
  }
  buffer->data = data;
  buffer->capacity = capacity;
  return true;
}

tape_status tape_chunk_buffer_add(
    tape_chunk_buffer* const buffer,
    const tape_message* const message) {
  const tape_bytes_view payload = message->payload;
  const data_message_header header = {
      .publish_ts = message->publish_ts,
      .source_ts = message->source_ts,
      .size = payload.size,
  };
  if (!reserve(buffer, buffer->size + sizeof(header) + payload.size)) {
    return TAPE_NO_MEMORY;
  }

  memcpy(buffer->data + buffer->size, &header, sizeof(header));
  buffer->size += sizeof(header);
  if (payload.size) {
    memcpy(buffer->data + buffer->size, payload.data, payload.size);
    buffer->size += payload.size;
  }

  if (!buffer->message_count) {
    buffer->publish = (tape_time_range){message->publish_ts, message->publish_ts};
    buffer->source = (tape_time_range){message->source_ts, message->source_ts};
  }
  extend_range(&buffer->publish, message->publish_ts);
  extend_range(&buffer->source, message->source_ts);
  ++buffer->message_count;
  return TAPE_OK;
}

void tape_chunk_buffer_clear(tape_chunk_buffer* const buffer) {
  *buffer = (tape_chunk_buffer){.data = buffer->data, .capacity = buffer->capacity};
}

void tape_chunk_buffer_free(tape_chunk_buffer* const buffer) {
  free(buffer->data);
  *buffer = (tape_chunk_buffer){};
}
