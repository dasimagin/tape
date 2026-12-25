#include "core/src/index/reader.h"

#include <stdlib.h>

// Chunks must be nonempty, ordered by offset and disjoint.
static bool valid_chunks(const tape_index* const index) {
  uint64_t end = sizeof(file_header);
  for (size_t i = 0; i < index->chunk_count; ++i) {
    const tape_chunk_descriptor* const chunk = &index->chunks[i];
    if (chunk->offset < end
        || !chunk->length
        || chunk->length > UINT64_MAX - chunk->offset
        || chunk->publish.min > chunk->publish.max
        || chunk->source.min > chunk->source.max) {
      return false;
    }
    end = chunk->offset + chunk->length;
  }
  return true;
}

tape_status tape_index_read(const tape_input* const input, tape_index* const out) {
  *out = (tape_index){};
  uint8_t header[sizeof(file_header)];
  tape_status status = tape_read_at(input, 0, header, sizeof(header));
  if (status == TAPE_OK) {
    status = tape_read_header(INDEX_MAGIC, (tape_bytes_view){header, sizeof(header)}, &out->uuid);
  }
  if (status != TAPE_OK) {
    return status;
  }

  const uint64_t size = input->size - sizeof(header);
  if (size % sizeof(tape_chunk_descriptor)) {
    return TAPE_CORRUPTED;
  }
  if (size > SIZE_MAX) {
    return TAPE_TOO_LARGE;
  }
  if (!size) {
    return TAPE_OK;
  }
  out->chunks = malloc((size_t)size);
  if (!out->chunks) {
    return TAPE_NO_MEMORY;
  }
  status = tape_read_at(input, sizeof(header), (uint8_t*)out->chunks, (size_t)size);
  if (status != TAPE_OK) {
    return status;
  }
  out->chunk_count = (size_t)size / sizeof(tape_chunk_descriptor);
  return valid_chunks(out) ? TAPE_OK : TAPE_CORRUPTED;
}
