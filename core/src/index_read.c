#include "core/src/index.h"
#include "core/src/io_internal.h"

#include <string.h>

tape_status tape_index_read_buffer(const tape_bytes_view buffer, tape_index_reader* const reader) {
  if (!reader || (!buffer.data && buffer.size)) {
    return TAPE_INVALID;
  }
  tape_uuid uuid;
  if (buffer.size < sizeof uuid.bytes) {
    return TAPE_CORRUPTED;
  }
  memcpy(uuid.bytes, buffer.data, sizeof uuid.bytes);
  if (!tape_uuid_is_valid(uuid)) {
    return TAPE_CORRUPTED;
  }
  *reader = (tape_index_reader){
      .uuid = uuid,
      .remaining = {buffer.data + sizeof uuid.bytes, buffer.size - sizeof uuid.bytes},
      .data_end = sizeof(tape_uuid),
  };
  return TAPE_OK;
}

static tape_status read_entry(tape_index_reader* const reader, tape_chunk_descriptor* const entry) {
  tape_bytes_view* const bytes = &reader->remaining;
  if (!bytes->size) {
    return TAPE_EOF;
  }
  if (bytes->size < TAPE_INDEX_ENTRY_SIZE) {
    return TAPE_CORRUPTED;
  }
  const tape_status status = tape_index_decode_entry(*bytes, entry);
  bytes->data += TAPE_INDEX_ENTRY_SIZE;
  bytes->size -= TAPE_INDEX_ENTRY_SIZE;
  return status;
}

tape_status tape_index_next(tape_index_reader* const reader, tape_chunk_descriptor* const out) {
  if (!reader || !out || !reader->data_end) {
    return TAPE_INVALID;
  }
  if (reader->status != TAPE_OK) {
    return reader->status;
  }
  tape_chunk_descriptor entry;
  tape_status status = read_entry(reader, &entry);
  if (status == TAPE_OK && entry.offset < reader->data_end) {
    status = TAPE_CORRUPTED;
  }
  if (status == TAPE_OK) {
    reader->data_end = entry.offset + entry.length;
    *out = entry;
  }
  reader->status = status;
  return status;
}
