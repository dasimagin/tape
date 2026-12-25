#include "core/src/data/reader.h"
#include "core/src/compress.h"

#include <string.h>

tape_status tape_chunk_read(
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_chunk* const chunk) {
  chunk->messages = (tape_bytes_view){};
  chunk->offset = 0;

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
  const tape_status status = tape_read_at(input, descriptor->offset, chunk->compressed.data, size);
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
  return tape_uncompress(
      compression,
      body,
      (size_t)header.uncompressed_size,
      &chunk->uncompressed,
      &chunk->messages);
}

tape_status tape_chunk_next(tape_chunk* const chunk, tape_message* const out) {
  const uint8_t* const data = chunk->messages.data + chunk->offset;
  const size_t left = chunk->messages.size - chunk->offset;
  if (!left) {
    return TAPE_EOF;
  }
  data_message_header header;
  if (left < sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  memcpy(&header, data, sizeof(header));
  if (header.size > left - sizeof(header)) {
    return TAPE_CORRUPTED;
  }

  const size_t size = (size_t)header.size;
  *out = (tape_message){
      .topic_id = chunk->topic_id,
      .publish_ts = header.publish_ts,
      .source_ts = header.source_ts,
      .payload = {data + sizeof(header), size},
  };
  chunk->offset += sizeof(header) + size;
  return TAPE_OK;
}

void tape_chunk_free(tape_chunk* const chunk) {
  tape_buffer_free(&chunk->compressed);
  tape_buffer_free(&chunk->uncompressed);
  *chunk = (tape_chunk){};
}
