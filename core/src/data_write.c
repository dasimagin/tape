#include "core/src/data_internal.h"

tape_status tape_data_write_buffer(const tape_meta *meta, uint8_t *data,
                                   size_t capacity, tape_data_writer *writer) {
  if (!writer || !data || !data_valid_meta(meta)) {
    return TAPE_INVALID;
  }
  if (capacity < sizeof meta->uuid.bytes) {
    return TAPE_NO_SPACE;
  }
  memcpy(data, meta->uuid.bytes, sizeof meta->uuid.bytes);
  *writer = (tape_data_writer){
      .meta = meta,
      .buffer = data,
      .capacity = capacity,
      .offset = sizeof meta->uuid.bytes,
  };
  return TAPE_OK;
}

tape_status tape_data_write_stream(const tape_meta *meta, tape_write_fn write,
                                   void *context, tape_data_writer *writer) {
  if (!writer || !write || !data_valid_meta(meta)) {
    return TAPE_INVALID;
  }
  if (!send_all(write, context, meta->uuid.bytes, sizeof meta->uuid.bytes)) {
    return TAPE_IO_ERROR;
  }
  *writer = (tape_data_writer){
      .meta = meta,
      .write = write,
      .context = context,
      .offset = sizeof meta->uuid.bytes,
  };
  return TAPE_OK;
}

void tape_data_writer_close(tape_data_writer *writer) {
  if (!writer) {
    return;
  }
  free(writer->raw.data);
  free(writer->stored.data);
  *writer = (tape_data_writer){};
}

static void message_header(uint8_t *p, const tape_message *message) {
  store_u64(p, message->publish_ts);
  store_u64(p + 8, message->source_ts);
  store_u64(p + 16, message->payload.size);
}

static void pack_messages(uint8_t *p, const tape_message *messages,
                          size_t count) {
  for (size_t i = 0; i < count; ++i) {
    tape_bytes_view bytes = messages[i].payload;
    message_header(p, &messages[i]);
    p += TAPE_MESSAGE_HEADER_SIZE;
    if (bytes.size) {
      memcpy(p, bytes.data, bytes.size);
    }
    p += bytes.size;
  }
}

static tape_status compress_body(tape_data_writer *w,
                                 tape_compression compression,
                                 const tape_message *messages, size_t count,
                                 size_t raw, size_t *stored) {
  size_t bound;
  if (compression == TAPE_COMPRESSION_LZ4) {
    if (raw > LZ4_MAX_INPUT_SIZE) {
      return TAPE_OVERFLOW;
    }
    bound = LZ4_compressBound((int)raw);
  } else if (compression == TAPE_COMPRESSION_ZSTD) {
    bound = ZSTD_compressBound(raw);
    if (!bound || ZSTD_isError(bound)) {
      return TAPE_OVERFLOW;
    }
  } else {
    return TAPE_INVALID;
  }
  if (!reserve_bytes(&w->raw, raw) || !reserve_bytes(&w->stored, bound)) {
    return TAPE_NO_MEMORY;
  }
  pack_messages(w->raw.data, messages, count);
  if (compression == TAPE_COMPRESSION_LZ4) {
    int n = LZ4_compress_default((const char *)w->raw.data,
                                 (char *)w->stored.data, (int)raw, (int)bound);
    if (!n) {
      return TAPE_INVALID;
    }
    *stored = (size_t)n;
  } else {
    size_t n = ZSTD_compress(w->stored.data, bound, w->raw.data, raw, 1);
    if (ZSTD_isError(n)) {
      return TAPE_INVALID;
    }
    *stored = n;
  }
  return TAPE_OK;
}

// Uncompressed streams send the caller's payloads directly.
static bool send_body(tape_data_writer *w, const tape_message *messages,
                      size_t count, const uint8_t *compressed, size_t stored) {
  if (compressed) {
    return send_all(w->write, w->context, compressed, stored);
  }
  for (size_t i = 0; i < count; ++i) {
    uint8_t header[TAPE_MESSAGE_HEADER_SIZE];
    message_header(header, &messages[i]);
    tape_bytes_view bytes = messages[i].payload;
    if (!send_all(w->write, w->context, header, sizeof header) ||
        !send_all(w->write, w->context, bytes.data, bytes.size)) {
      return false;
    }
  }
  return true;
}

tape_status tape_data_append_chunk(tape_data_writer *w, tape_topic_id topic,
                                   const tape_message *messages, size_t count,
                                   tape_chunk_descriptor *entry) {
  if (!w || !w->meta || !messages || !count || !entry) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  const tape_topic_descriptor *descriptor = find_topic(w->meta, topic);
  if (!descriptor) {
    return TAPE_INVALID;
  }
  if (count > SIZE_MAX / TAPE_MESSAGE_HEADER_SIZE) {
    return TAPE_OVERFLOW;
  }
  size_t raw = count * TAPE_MESSAGE_HEADER_SIZE;
  tape_chunk_descriptor chunk = {
      .topic_id = topic,
      .offset = w->offset,
      .message_count = count,
      .publish = {UINT64_MAX, 0},
      .source = {UINT64_MAX, 0},
  };
  for (size_t i = 0; i < count; ++i) {
    const tape_message *m = &messages[i];
    if (m->payload.size && !m->payload.data) {
      return TAPE_INVALID;
    }
    if (m->payload.size > SIZE_MAX - raw) {
      return TAPE_OVERFLOW;
    }
    raw += m->payload.size;
    include_time(&chunk.publish, m->publish_ts);
    include_time(&chunk.source, m->source_ts);
  }

  size_t stored = raw;
  const uint8_t *compressed = nullptr;
  if (descriptor->compression != TAPE_COMPRESSION_NONE) {
    tape_status status = compress_body(w, descriptor->compression, messages,
                                       count, raw, &stored);
    if (status != TAPE_OK) {
      return status;
    }
    compressed = w->stored.data;
  }
  uint8_t header[TAPE_CHUNK_HEADER_SIZE] = {};
  uint64_t available = UINT64_MAX - w->offset;
  if (available < sizeof header || stored > available - sizeof header) {
    return TAPE_OVERFLOW;
  }
  chunk.length = (uint64_t)stored + sizeof header;
  store_u32(header, topic);
  store_u64(header + 4, count);
  store_u64(header + 12, stored);
  store_u64(header + 20, raw);
  if (w->buffer) {
    if (chunk.length > w->capacity - w->offset) {
      return TAPE_NO_SPACE;
    }
    uint8_t *p = w->buffer + w->offset;
    memcpy(p, header, sizeof header);
    if (compressed) {
      memcpy(p + sizeof header, compressed, stored);
    } else {
      pack_messages(p + sizeof header, messages, count);
    }
  } else if (!send_all(w->write, w->context, header, sizeof header) ||
             !send_body(w, messages, count, compressed, stored)) {
    w->status = TAPE_IO_ERROR;
    return w->status;
  }
  w->offset += chunk.length;
  *entry = chunk;
  return TAPE_OK;
}
