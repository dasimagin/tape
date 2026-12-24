#include "core/src/index/writer.h"
#include "core/src/data.h"
#include "core/src/meta/writer.h"
#include <tape/core.h>

#include <stdlib.h>
#include <string.h>

struct tape_writer {
  tape_sink sink;
  tape_meta_writer meta_writer;
  tape_index_writer index_writer;
  tape_data_writer data;
  tape_status status;
  tape_writer_options options;
  tape_topic_id topic;
  tape_time_range publish;
  tape_message* messages;
  size_t count, capacity;
  uint8_t* payload;
  size_t used, allocated;
};

static void destroy(tape_writer* const w) {
  tape_data_writer_close(&w->data);
  tape_index_writer_close(&w->index_writer);
  tape_meta_writer_close(&w->meta_writer);
  free(w->messages);
  free(w->payload);
  free(w);
}

tape_status tape_writer_open(
    const tape_uuid uuid,
    const tape_sink* const sink,
    const tape_writer_options* const options,
    tape_writer** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!tape_uuid_is_valid(uuid)
      || !sink
      || !sink->meta.write
      || !sink->index.write
      || !sink->data.write
      || (options && !options->chunk_bytes)) {
    return TAPE_INVALID;
  }
  tape_writer* const w = calloc(1, sizeof *w);
  if (!w) {
    return TAPE_NO_MEMORY;
  }
  const tape_writer_options defaults = {.chunk_bytes = 1 << 20};
  w->options = options ? *options : defaults;
  w->sink = *sink;
  tape_status status = tape_meta_writer_open(uuid, w->sink.meta, &w->meta_writer);
  if (status == TAPE_OK) {
    status = tape_data_write_stream(
        &w->meta_writer.meta,
        w->sink.data.write,
        w->sink.data.context,
        &w->data);
  }
  if (status == TAPE_OK) {
    status = tape_index_writer_open(uuid, w->sink.index, &w->index_writer);
  }
  if (status != TAPE_OK) {
    destroy(w);
  } else {
    *out = w;
  }
  return status;
}

tape_status tape_writer_add_type(
    tape_writer* const w,
    const tape_string_view name,
    const tape_string_view encoding,
    const tape_bytes_view schema,
    tape_type_id* const id) {
  if (!w || !id) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  const tape_string_view raw = {"raw", 3};
  const tape_status status =
      tape_meta_writer_add_type(&w->meta_writer, name, encoding.size ? encoding : raw, schema, id);
  if (status == TAPE_IO_ERROR) {
    w->status = status;
  }
  return status;
}

tape_status tape_writer_add_topic(
    tape_writer* const w,
    const tape_string_view name,
    const tape_type_id type_id,
    const tape_compression compression,
    tape_topic_id* const id) {
  if (!w || !id) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  const tape_status status =
      tape_meta_writer_add_topic(&w->meta_writer, name, type_id, compression, id);
  if (status == TAPE_IO_ERROR) {
    w->status = status;
  }
  return status;
}

static void extend(tape_time_range* const range, const tape_time_range next) {
  if (next.min < range->min) {
    range->min = next.min;
  }
  if (next.max > range->max) {
    range->max = next.max;
  }
}

static tape_status commit(
    tape_writer* const w,
    const tape_message* const messages,
    const size_t count) {
  tape_chunk_descriptor entry;
  tape_status status = tape_data_append_chunk(&w->data, w->topic, messages, count, &entry);
  if (status == TAPE_OK) {
    status = tape_index_writer_append(&w->index_writer, &entry);
  }
  return w->status = status;
}

static tape_status drain(tape_writer* const w) {
  if (w->status != TAPE_OK || !w->count) {
    return w->status;
  }
  // Resolve pointers only after the payload buffer has stopped growing.
  size_t offset = 0;
  for (size_t i = 0; i < w->count; ++i) {
    tape_bytes_view* const p = &w->messages[i].payload;
    p->data = p->size ? w->payload + offset : nullptr;
    offset += p->size;
  }
  const tape_status status = commit(w, w->messages, w->count);
  w->count = w->used = 0;
  return status;
}

tape_status tape_writer_write(tape_writer* const w, const tape_message* const message) {
  if (!w
      || !message
      || message->topic_id >= w->meta_writer.meta.topic_count
      || (message->payload.size && !message->payload.data)) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  if (message->payload.size > SIZE_MAX - TAPE_MESSAGE_HEADER_SIZE) {
    return TAPE_INVALID;
  }
  const size_t size = TAPE_MESSAGE_HEADER_SIZE + message->payload.size;
  const tape_writer_options* const options = &w->options;
  const size_t pending = w->used + w->count * TAPE_MESSAGE_HEADER_SIZE;
  tape_time_range publish = {message->publish_ts, message->publish_ts};
  if (w->count) {
    if (options->chunk_duration_ns) {
      extend(&publish, w->publish);
    }
    if (message->topic_id != w->topic
        || size > options->chunk_bytes - pending
        || (options->chunk_duration_ns && publish.max - publish.min > options->chunk_duration_ns)) {
      if (drain(w) != TAPE_OK) {
        return w->status;
      }
      publish = (tape_time_range){message->publish_ts, message->publish_ts};
    }
  }
  w->topic = message->topic_id;
  if (size >= options->chunk_bytes) {
    return commit(w, message, 1);
  }
  if (w->count == w->capacity) {
    if (w->capacity > SIZE_MAX / sizeof *w->messages / 2) {
      return TAPE_NO_MEMORY;
    }
    const size_t capacity = w->capacity ? 2 * w->capacity : 16;
    void* const next = realloc(w->messages, capacity * sizeof *w->messages);
    if (!next) {
      return TAPE_NO_MEMORY;
    }
    w->messages = next;
    w->capacity = capacity;
  }
  const size_t need = w->used + message->payload.size;
  if (need > w->allocated) {
    const size_t capacity = need > options->chunk_bytes / 2 ? options->chunk_bytes : 2 * need;
    void* const next = realloc(w->payload, capacity);
    if (!next) {
      return TAPE_NO_MEMORY;
    }
    w->payload = next;
    w->allocated = capacity;
  }
  if (message->payload.size) {
    memcpy(w->payload + w->used, message->payload.data, message->payload.size);
  }
  w->used = need;
  w->messages[w->count] = *message;
  w->messages[w->count++].payload.data = nullptr;
  w->publish = publish;
  if (w->count == options->chunk_messages
      || (options->chunk_duration_ns && publish.max - publish.min == options->chunk_duration_ns)
      || w->used + w->count * TAPE_MESSAGE_HEADER_SIZE == options->chunk_bytes) {
    return drain(w);
  }
  return TAPE_OK;
}

tape_status tape_writer_close(tape_writer* const w) {
  if (!w) {
    return TAPE_INVALID;
  }
  const tape_status status = drain(w);
  destroy(w);
  return status;
}
