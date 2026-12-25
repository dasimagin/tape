#include "core/src/data/reader.h"
#include "core/src/compress.h"

#include <string.h>

// Check the chunk header and uncompress the body.
static tape_status uncompress_chunk(
    const tape_bytes_view bytes,
    const tape_topic_id topic_id,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_chunk* const out) {
  data_chunk_header header;
  memcpy(&header, bytes.data, sizeof(header));
  const tape_bytes_view body = {bytes.data + sizeof(header), bytes.size - sizeof(header)};
  if (header.topic_id != topic_id || header.compressed_size != body.size) {
    return TAPE_CORRUPTED;
  }
  if (header.uncompressed_size > max_chunk_bytes) {
    return TAPE_TOO_LARGE;
  }
  const size_t size = (size_t)header.uncompressed_size;
  return tape_uncompress(compression, body, size, &out->bytes, &out->messages);
}

tape_status tape_chunk_read(
    const tape_input* const input,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_chunk* const out) {
  *out = (tape_chunk){};
  if (descriptor->length < sizeof(data_chunk_header)) {
    return TAPE_CORRUPTED;
  }
  if (descriptor->length - sizeof(data_chunk_header) > max_chunk_bytes) {
    return TAPE_TOO_LARGE;
  }
  const size_t size = (size_t)descriptor->length;
  tape_buffer buffer = {};
  if (!tape_buffer_reserve(&buffer, size)) {
    return TAPE_NO_MEMORY;
  }
  buffer.size = size;
  tape_status status = tape_read_at(input, descriptor->offset, buffer.data, size);
  if (status == TAPE_OK) {
    const tape_bytes_view bytes = {buffer.data, buffer.size};
    status = uncompress_chunk(bytes, descriptor->topic_id, compression, max_chunk_bytes, out);
  }
  if (status != TAPE_OK) {
    tape_buffer_free(&buffer);
    tape_chunk_free(out);
    return status;
  }
  if (out->bytes.data) {
    tape_buffer_free(&buffer);
  } else {
    // Without compression the messages are in the buffer from the file.
    out->bytes = buffer;
  }
  return TAPE_OK;
}

void tape_chunk_free(tape_chunk* const chunk) {
  tape_buffer_free(&chunk->bytes);
  *chunk = (tape_chunk){};
}
