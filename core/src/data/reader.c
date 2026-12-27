#include "core/src/data/reader.h"
#include "core/src/compress.h"

#include <string.h>

tape_status tape_chunk_read(
    const tape_bytes_view bytes,
    const tape_chunk_descriptor* const descriptor,
    const tape_compression compression,
    const size_t max_chunk_bytes,
    tape_chunk* const out) {
  *out = (tape_chunk){};
  data_chunk_header header;
  if (bytes.size != descriptor->length || bytes.size < sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  memcpy(&header, bytes.data, sizeof(header));
  const tape_bytes_view body = {bytes.data + sizeof(header), bytes.size - sizeof(header)};
  if (header.topic_id != descriptor->topic_id || header.compressed_size != body.size) {
    return TAPE_CORRUPTED;
  }
  if (header.uncompressed_size > max_chunk_bytes) {
    return TAPE_TOO_LARGE;
  }
  const size_t size = (size_t)header.uncompressed_size;
  const tape_status status = tape_uncompress(compression, body, size, &out->bytes, &out->messages);
  if (status != TAPE_OK) {
    tape_chunk_free(out);
    return status;
  }
  if (out->messages.size && !out->bytes.data) {
    // Without compression the messages are still in the bytes of the caller.
    if (!tape_buffer_reserve(&out->bytes, size)) {
      tape_chunk_free(out);
      return TAPE_NO_MEMORY;
    }
    memcpy(out->bytes.data, out->messages.data, size);
    out->bytes.size = size;
    out->messages.data = out->bytes.data;
  }
  return TAPE_OK;
}

void tape_chunk_free(tape_chunk* const chunk) {
  tape_buffer_free(&chunk->bytes);
  *chunk = (tape_chunk){};
}
