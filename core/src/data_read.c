#include "core/src/data_internal.h"

#include <limits.h>

tape_status tape_data_read_buffer(
    const tape_meta* const meta,
    const tape_bytes_view buffer,
    const size_t max_body_size,
    tape_data_reader* const reader) {
  if (!reader || !data_valid_meta(meta) || (buffer.size && !buffer.data)) {
    return TAPE_INVALID;
  }
  if (buffer.size < sizeof meta->uuid.bytes) {
    return TAPE_CORRUPTED;
  }
  if (memcmp(buffer.data, meta->uuid.bytes, sizeof meta->uuid.bytes)) {
    return TAPE_CORRUPTED;
  }
  *reader = (tape_data_reader){
      .meta = meta,
      .buffer = buffer,
      .max_body_size = max_body_size,
      .offset = sizeof meta->uuid.bytes,
  };
  return TAPE_OK;
}

tape_status tape_data_read_stream(
    const tape_meta* const meta,
    const tape_stream_read_fn read,
    void* const context,
    const size_t max_body_size,
    tape_data_reader* const reader) {
  if (!reader || !read || !data_valid_meta(meta)) {
    return TAPE_INVALID;
  }
  tape_uuid uuid;
  const tape_status status = read_exact(read, context, uuid.bytes, sizeof uuid.bytes, nullptr);
  if (status != TAPE_OK) {
    return status;
  }
  if (memcmp(uuid.bytes, meta->uuid.bytes, sizeof uuid.bytes)) {
    return TAPE_CORRUPTED;
  }
  *reader = (tape_data_reader){
      .meta = meta,
      .read = read,
      .context = context,
      .max_body_size = max_body_size,
      .offset = sizeof uuid.bytes,
  };
  return TAPE_OK;
}

void tape_data_reader_close(tape_data_reader* const reader) {
  if (!reader) {
    return;
  }
  free(reader->raw.data);
  free(reader->stored.data);
  *reader = (tape_data_reader){};
}

tape_status tape_message_next(tape_bytes_view* const cursor, tape_message* const out) {
  if (!cursor || !out || (cursor->size && !cursor->data)) {
    return TAPE_INVALID;
  }
  if (!cursor->size) {
    return TAPE_EOF;
  }
  if (cursor->size < TAPE_MESSAGE_HEADER_SIZE) {
    return TAPE_CORRUPTED;
  }
  const uint8_t* const p = cursor->data;
  const uint64_t size = load_u64(p + 16);
  if (size > cursor->size - TAPE_MESSAGE_HEADER_SIZE) {
    return TAPE_CORRUPTED;
  }
  *out = (tape_message){
      .publish_ts = load_u64(p),
      .source_ts = load_u64(p + 8),
      .payload = {p + TAPE_MESSAGE_HEADER_SIZE, (size_t)size},
  };
  cursor->data += TAPE_MESSAGE_HEADER_SIZE + (size_t)size;
  cursor->size -= TAPE_MESSAGE_HEADER_SIZE + (size_t)size;
  return TAPE_OK;
}

static tape_status decode_body(
    tape_data_reader* const r,
    const tape_compression compression,
    const tape_bytes_view stored,
    const size_t raw,
    tape_bytes_view* const out) {
  if (compression == TAPE_COMPRESSION_NONE) {
    *out = stored;
    return TAPE_OK;
  }
  if (compression == TAPE_COMPRESSION_ZSTD) {
    const size_t frame = ZSTD_findFrameCompressedSize(stored.data, stored.size);
    if (ZSTD_isError(frame) || frame != stored.size) {
      return TAPE_CORRUPTED;
    }
    const unsigned long long size = ZSTD_getFrameContentSize(stored.data, stored.size);
    if (size == ZSTD_CONTENTSIZE_ERROR || (size != ZSTD_CONTENTSIZE_UNKNOWN && size != raw)) {
      return TAPE_CORRUPTED;
    }
  }
  if (!reserve_bytes(&r->raw, raw)) {
    return TAPE_NO_MEMORY;
  }
  if (compression == TAPE_COMPRESSION_LZ4) {
    const int n = LZ4_decompress_safe(
        (const char*)stored.data,
        (char*)r->raw.data,
        (int)stored.size,
        (int)raw);
    if (n != (int)raw) {
      return TAPE_CORRUPTED;
    }
  } else {
    const size_t n = ZSTD_decompress(r->raw.data, raw, stored.data, stored.size);
    if (ZSTD_isError(n) || n != raw) {
      return TAPE_CORRUPTED;
    }
  }
  *out = (tape_bytes_view){r->raw.data, raw};
  return TAPE_OK;
}

static bool covers(const tape_time_range bounds, const tape_time_range actual) {
  return bounds.min <= actual.min && actual.max <= bounds.max;
}

static tape_status read_chunk(
    tape_data_reader* const r,
    const tape_chunk_descriptor* const expected,
    tape_chunk* const out,
    const bool range) {
  const uint64_t offset = expected ? expected->offset : r->offset;
  if (offset < sizeof(tape_uuid)) {
    return TAPE_CORRUPTED;
  }
  const uint64_t pos = range ? 0 : offset;
  uint8_t header[TAPE_CHUNK_HEADER_SIZE];
  if (r->read) {
    bool eof = false;
    const tape_status status = read_exact(r->read, r->context, header, sizeof header, &eof);
    if (status != TAPE_OK) {
      return status;
    }
    if (eof) {
      return expected ? TAPE_CORRUPTED : TAPE_EOF;
    }
  } else {
    if (!expected && offset == r->buffer.size) {
      return TAPE_EOF;
    }
    if (pos > r->buffer.size || r->buffer.size - pos < sizeof header) {
      return TAPE_CORRUPTED;
    }
    memcpy(header, r->buffer.data + pos, sizeof header);
  }

  const tape_topic_id id = load_u32(header);
  const tape_topic_descriptor* const topic = find_topic(r->meta, id);
  if (!topic || topic->compression > TAPE_COMPRESSION_ZSTD) {
    return TAPE_CORRUPTED;
  }
  const uint64_t count = load_u64(header + 4);
  const uint64_t stored = load_u64(header + 12);
  const uint64_t raw = load_u64(header + 20);
  if (!stored || !count || count > raw / TAPE_MESSAGE_HEADER_SIZE) {
    return TAPE_CORRUPTED;
  }
  if (stored > UINT64_MAX - sizeof header || offset > UINT64_MAX - sizeof header - stored) {
    return TAPE_CORRUPTED;
  }
  const uint64_t length = sizeof header + stored;
  if (expected && (expected->topic_id != id || expected->length != length ||
                   expected->message_count != count)) {
    return TAPE_CORRUPTED;
  }
  if (topic->compression == TAPE_COMPRESSION_NONE && stored != raw) {
    return TAPE_CORRUPTED;
  }
  if (stored > r->max_body_size || raw > r->max_body_size) {
    return TAPE_TOO_LARGE;
  }
  if (topic->compression == TAPE_COMPRESSION_LZ4 &&
      (stored > INT_MAX || raw > LZ4_MAX_INPUT_SIZE)) {
    return TAPE_CORRUPTED;
  }

  tape_bytes_view bytes;
  if (r->read) {
    if (!reserve_bytes(&r->stored, (size_t)stored)) {
      return TAPE_NO_MEMORY;
    }
    const tape_status status =
        read_exact(r->read, r->context, r->stored.data, (size_t)stored, nullptr);
    if (status != TAPE_OK) {
      return status;
    }
    bytes = (tape_bytes_view){r->stored.data, (size_t)stored};
  } else {
    if (length > r->buffer.size - pos) {
      return TAPE_CORRUPTED;
    }
    bytes = (tape_bytes_view){r->buffer.data + pos + sizeof header, (size_t)stored};
  }

  tape_bytes_view body;
  const tape_status status = decode_body(r, topic->compression, bytes, (size_t)raw, &body);
  if (status != TAPE_OK) {
    return status;
  }
  tape_chunk_descriptor entry = {
      .topic_id = id,
      .offset = offset,
      .length = length,
      .message_count = count,
      .publish = {UINT64_MAX, 0},
      .source = {UINT64_MAX, 0},
  };
  tape_bytes_view cursor = body;
  for (uint64_t i = 0; i < count; ++i) {
    tape_message m;
    if (tape_message_next(&cursor, &m) != TAPE_OK) {
      return TAPE_CORRUPTED;
    }
    include_time(&entry.publish, m.publish_ts);
    include_time(&entry.source, m.source_ts);
  }
  if (cursor.size) {
    return TAPE_CORRUPTED;
  }
  if (expected &&
      (!covers(expected->publish, entry.publish) || !covers(expected->source, entry.source))) {
    return TAPE_CORRUPTED;
  }
  *out = (tape_chunk){entry, body};
  r->offset = offset + length;
  return TAPE_OK;
}

tape_status tape_data_next(tape_data_reader* const reader, tape_chunk* const out) {
  if (!reader || !reader->meta || !out) {
    return TAPE_INVALID;
  }
  if (reader->status == TAPE_OK) {
    reader->status = read_chunk(reader, nullptr, out, false);
  }
  return reader->status;
}

tape_status tape_data_read_indexed(
    tape_data_reader* const reader,
    const tape_chunk_descriptor* const entry,
    tape_chunk* const out) {
  if (!reader || !reader->meta || !entry || !out) {
    return TAPE_INVALID;
  }
  reader->status = read_chunk(reader, entry, out, false);
  return reader->status;
}

tape_status tape_data_read_range(
    tape_data_reader* const reader,
    const tape_chunk_descriptor* const entry,
    const tape_bytes_view bytes,
    tape_chunk* const out) {
  if (!reader || !reader->meta || reader->read || !entry || !out || !bytes.data ||
      bytes.size != entry->length) {
    return TAPE_INVALID;
  }
  if (reader->status != TAPE_OK) {
    return reader->status;
  }
  const tape_bytes_view saved = reader->buffer;
  reader->buffer = bytes;
  reader->status = read_chunk(reader, entry, out, true);
  reader->buffer = saved;
  return reader->status;
}
