#include "core/src/index.h"
#include "core/src/io_internal.h"

#include <string.h>

tape_status tape_index_read_buffer(const tape_bytes_view buffer, tape_index_reader* const reader) {
  if (!reader || (!buffer.data && buffer.size)) {
    return TAPE_INVALID;
  }
  tape_uuid uuid;
  if (buffer.size < sizeof uuid.bytes) {
    return TAPE_TRUNCATED;
  }
  memcpy(uuid.bytes, buffer.data, sizeof uuid.bytes);
  if (!tape_uuid_is_valid(uuid)) {
    return TAPE_INVALID;
  }
  *reader = (tape_index_reader){
      .uuid = uuid,
      .remaining = {buffer.data + sizeof uuid.bytes, buffer.size - sizeof uuid.bytes},
      .data_end = sizeof(tape_uuid),
  };
  return TAPE_OK;
}

tape_status tape_index_read_stream(
    const tape_stream_read_fn read,
    void* const context,
    tape_index_reader* const reader) {
  if (!reader || !read) {
    return TAPE_INVALID;
  }
  tape_uuid uuid;
  const tape_status status = read_exact(read, context, uuid.bytes, sizeof uuid.bytes, nullptr);
  if (status != TAPE_OK) {
    return status;
  }
  if (!tape_uuid_is_valid(uuid)) {
    return TAPE_INVALID;
  }
  *reader = (tape_index_reader){
      .uuid = uuid,
      .read = read,
      .context = context,
      .data_end = sizeof(tape_uuid),
  };
  return TAPE_OK;
}

static tape_status read_entry(tape_index_reader* const reader, tape_chunk_descriptor* const entry) {
  if (reader->read) {
    uint8_t record[TAPE_INDEX_ENTRY_SIZE];
    bool eof = false;
    const tape_status status =
        read_exact(reader->read, reader->context, record, sizeof record, &eof);
    if (status != TAPE_OK) {
      return status;
    }
    if (eof) {
      return TAPE_EOF;
    }
    return tape_index_decode_entry((tape_bytes_view){record, sizeof record}, entry);
  }
  tape_bytes_view* const bytes = &reader->remaining;
  if (!bytes->size) {
    return TAPE_EOF;
  }
  if (bytes->size < TAPE_INDEX_ENTRY_SIZE) {
    return TAPE_TRUNCATED;
  }
  const tape_status status = tape_index_decode_entry(*bytes, entry);
  bytes->data += TAPE_INDEX_ENTRY_SIZE;
  bytes->size -= TAPE_INDEX_ENTRY_SIZE;
  return status;
}

static tape_status next(
    tape_index_reader* const reader,
    tape_chunk_descriptor* const out,
    const bool prefix) {
  if (!reader || !out || !reader->data_end) {
    return TAPE_INVALID;
  }
  if (reader->status != TAPE_OK) {
    return reader->status;
  }
  tape_chunk_descriptor entry;
  tape_status status = read_entry(reader, &entry);
  if (status == TAPE_STOP && reader->remaining.size) {
    status = TAPE_INVALID;
  }
  if (prefix && status == TAPE_TRUNCATED) {
    status = TAPE_EOF;
  }
  if (status == TAPE_OK && entry.offset < reader->data_end) {
    status = TAPE_INVALID;
  }
  if (status == TAPE_OK) {
    reader->data_end = entry.offset + entry.length;
    *out = entry;
  }
  reader->status = status;
  return status;
}

tape_status tape_index_next(tape_index_reader* const reader, tape_chunk_descriptor* const out) {
  return next(reader, out, false);
}

tape_status tape_index_next_prefix(
    tape_index_reader* const reader,
    tape_chunk_descriptor* const out) {
  return next(reader, out, true);
}
