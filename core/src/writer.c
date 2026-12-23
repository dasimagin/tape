#include "core/src/data.h"
#include "core/src/meta_internal.h"
#include <tape/core.h>

#include <stdlib.h>
#include <string.h>

struct tape_writer {
  tape_sink sink;
  tape_meta meta;
  tape_topic_descriptor* topics;
  tape_type_descriptor* types;
  tape_data_writer data;
  tape_status status;
  tape_writer_options options;
  tape_index_segment segment;
  uint64_t index_offset;
  tape_topic_id topic;
  tape_time_range publish;
  tape_message* messages;
  size_t count, capacity;
  uint8_t* payload;
  size_t used, allocated;
};

static bool flush_stream(const tape_output stream) {
  return !stream.flush || stream.flush(stream.context);
}

static void destroy(tape_writer* const w) {
  tape_data_writer_close(&w->data);
  for (size_t i = 0; i < w->meta.topic_count; ++i) {
    free((void*)w->topics[i].name.data);
  }
  for (size_t i = 0; i < w->meta.type_count; ++i) {
    free((void*)w->types[i].name.data);
  }
  free(w->types);
  free(w->topics);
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
  if (!tape_uuid_is_valid(uuid) || !sink || !sink->meta.write || !sink->index.write ||
      !sink->data.write || (options && !options->chunk.bytes)) {
    return TAPE_INVALID;
  }
  tape_writer* const w = calloc(1, sizeof *w);
  if (!w) {
    return TAPE_NO_MEMORY;
  }
  w->meta.uuid = uuid;
  const tape_writer_options defaults = {
      .chunk = {.bytes = 1 << 20},
      .segment = {.count = 256},
  };
  w->options = options ? *options : defaults;
  // Index entries have a fixed size. A segment holds at least one entry.
  tape_block_limits* const segment = &w->options.segment;
  if (segment->bytes) {
    size_t entries = segment->bytes / TAPE_INDEX_ENTRY_SIZE;
    if (!entries) {
      entries = 1;
    }
    if (!segment->count || entries < segment->count) {
      segment->count = entries;
    }
  }
  w->index_offset = sizeof(tape_uuid);
  w->sink = *sink;
  const tape_index empty = {.uuid = uuid};
  tape_status status = tape_meta_write_stream(&w->meta, w->sink.meta.write, w->sink.meta.context);
  if (status == TAPE_OK) {
    status = tape_data_write_stream(&w->meta, w->sink.data.write, w->sink.data.context, &w->data);
  }
  if (status == TAPE_OK) {
    status = tape_index_write_stream(&empty, w->sink.index.write, w->sink.index.context);
  }
  if (status == TAPE_OK) {
    status = tape_writer_flush(w);
  }
  if (status != TAPE_OK) {
    destroy(w);
  } else {
    *out = w;
  }
  return status;
}

static bool same_string(const tape_string_view a, const tape_string_view b) {
  return a.size == b.size && !memcmp(a.data, b.data, a.size);
}

tape_status tape_writer_add_type(
    tape_writer* const w,
    const tape_string_view name,
    tape_string_view encoding,
    const tape_bytes_view schema,
    tape_type_id* const id) {
  if (!w || !id) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  if (!encoding.size) {
    encoding = (tape_string_view){"raw", 3};
  }
  tape_type_descriptor type = {.name = name, .encoding = encoding, .schema = schema};
  size_t size = 0;
  tape_status status = meta_add_type_size(&type, &size);
  if (status != TAPE_OK) {
    return status;
  }
  const size_t n = w->meta.type_count;
  for (size_t i = 0; i < n; ++i) {
    const tape_type_descriptor* const t = &w->types[i];
    if (same_string(t->encoding, encoding) && same_string(t->name, name) &&
        t->schema.size == schema.size &&
        (!t->schema.size || !memcmp(t->schema.data, schema.data, t->schema.size))) {
      *id = t->id;
      return TAPE_ALREADY_EXISTS;
    }
  }
  if (n >= UINT32_MAX || n >= SIZE_MAX / sizeof *w->types) {
    return TAPE_NO_MEMORY;
  }
  tape_type_descriptor* const types = realloc(w->types, (n + 1) * sizeof *types);
  if (!types) {
    return TAPE_NO_MEMORY;
  }
  w->meta.types = w->types = types;
  char* const copy = malloc(name.size + encoding.size + schema.size);
  if (!copy) {
    return TAPE_NO_MEMORY;
  }
  memcpy(copy, name.data, name.size);
  memcpy(copy + name.size, encoding.data, encoding.size);
  type.id = (tape_type_id)n;
  type.name.data = copy;
  type.encoding.data = copy + name.size;
  type.schema.data = nullptr;
  if (schema.size) {
    uint8_t* const data = (uint8_t*)copy + name.size + encoding.size;
    memcpy(data, schema.data, schema.size);
    type.schema.data = data;
  }
  status = tape_meta_append_type(&type, w->sink.meta.write, w->sink.meta.context);
  if (status != TAPE_OK) {
    free(copy);
    return w->status = status;
  }
  types[n] = type;
  w->meta.type_count++;
  *id = type.id;
  return TAPE_OK;
}

tape_status tape_writer_add_topic(
    tape_writer* const w,
    const tape_string_view name,
    const tape_type_id type_id,
    const tape_compression compression,
    tape_topic_id* const id) {
  if (!w || !id || type_id >= w->meta.type_count) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  const size_t n = w->meta.topic_count;
  if (n >= UINT32_MAX || n >= SIZE_MAX / sizeof *w->topics) {
    return TAPE_NO_MEMORY;
  }
  tape_topic_descriptor topic = {
      .id = (tape_topic_id)n,
      .name = name,
      .type_id = type_id,
      .compression = compression,
  };
  size_t size = 0;
  tape_status status = meta_add_topic_size(&topic, &size);
  if (status != TAPE_OK) {
    return status;
  }
  for (size_t i = 0; i < n; ++i) {
    if (same_string(name, w->topics[i].name)) {
      *id = w->topics[i].id;
      return TAPE_ALREADY_EXISTS;
    }
  }

  tape_topic_descriptor* const topics = realloc(w->topics, (n + 1) * sizeof *topics);
  if (!topics) {
    return TAPE_NO_MEMORY;
  }
  w->meta.topics = w->topics = topics;
  char* const copy = malloc(name.size);
  if (!copy) {
    return TAPE_NO_MEMORY;
  }
  memcpy(copy, name.data, name.size);
  topic.name.data = copy;
  status = tape_meta_append_topic(&topic, w->sink.meta.write, w->sink.meta.context);
  if (status != TAPE_OK) {
    free(copy);
    return w->status = status;
  }
  topics[n] = topic;
  w->meta.topic_count++;
  *id = topic.id;
  return TAPE_OK;
}

static tape_status publish_segment(tape_writer* const w) {
  if (!w->segment.length) {
    return TAPE_OK;
  }
  tape_status status =
      tape_meta_append_segment(&w->segment, w->sink.meta.write, w->sink.meta.context);
  if (status == TAPE_OK && !flush_stream(w->sink.meta)) {
    status = TAPE_IO_ERROR;
  }
  w->segment.length = 0;
  return w->status = status;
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
  if (w->index_offset > UINT64_MAX - TAPE_INDEX_ENTRY_SIZE) {
    return w->status = TAPE_INVALID;
  }
  // Close short runs before committing the next topic's first entry.
  if (w->segment.length && w->segment.topic_id != w->topic && publish_segment(w) != TAPE_OK) {
    return w->status;
  }
  tape_chunk_descriptor entry;
  tape_status status = tape_data_append_chunk(&w->data, w->topic, messages, count, &entry);
  if (status != TAPE_OK) {
    return w->status = status;
  }
  if (!flush_stream(w->sink.meta) || !flush_stream(w->sink.data)) {
    return w->status = TAPE_IO_ERROR;
  }
  status = tape_index_append_entry(&entry, w->sink.index.write, w->sink.index.context);
  if (status != TAPE_OK) {
    return w->status = status;
  }
  if (!flush_stream(w->sink.index)) {
    return w->status = TAPE_IO_ERROR;
  }
  const uint64_t offset = w->index_offset;
  w->index_offset += TAPE_INDEX_ENTRY_SIZE;
  const tape_block_limits* const limits = &w->options.segment;
  if (!limits->count && !limits->duration_ns) {
    return TAPE_OK;
  }

  tape_index_segment* const s = &w->segment;
  if (s->length && limits->duration_ns) {
    tape_time_range combined = s->publish;
    extend(&combined, entry.publish);
    if (combined.max - combined.min > limits->duration_ns && publish_segment(w) != TAPE_OK) {
      return w->status;
    }
  }
  if (!s->length) {
    *s = (tape_index_segment){
        .topic_id = entry.topic_id,
        .offset = offset,
        .publish = entry.publish,
        .source = entry.source,
    };
  }
  extend(&s->publish, entry.publish);
  extend(&s->source, entry.source);
  s->length += TAPE_INDEX_ENTRY_SIZE;
  if ((limits->count && s->length / TAPE_INDEX_ENTRY_SIZE >= limits->count) ||
      (limits->duration_ns && s->publish.max - s->publish.min >= limits->duration_ns)) {
    return publish_segment(w);
  }
  return TAPE_OK;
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
  if (!w || !message || message->topic_id >= w->meta.topic_count ||
      (message->payload.size && !message->payload.data)) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  if (message->payload.size > SIZE_MAX - TAPE_MESSAGE_HEADER_SIZE) {
    return TAPE_INVALID;
  }
  const size_t size = TAPE_MESSAGE_HEADER_SIZE + message->payload.size;
  const tape_block_limits* const limits = &w->options.chunk;
  const size_t pending = w->used + w->count * TAPE_MESSAGE_HEADER_SIZE;
  tape_time_range publish = {message->publish_ts, message->publish_ts};
  if (w->count) {
    if (limits->duration_ns) {
      extend(&publish, w->publish);
    }
    if (message->topic_id != w->topic || size > limits->bytes - pending ||
        (limits->duration_ns && publish.max - publish.min > limits->duration_ns)) {
      if (drain(w) != TAPE_OK) {
        return w->status;
      }
      publish = (tape_time_range){message->publish_ts, message->publish_ts};
    }
  }
  w->topic = message->topic_id;
  if (size >= limits->bytes) {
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
    const size_t capacity = need > limits->bytes / 2 ? limits->bytes : 2 * need;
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
  if (w->count == limits->count ||
      (limits->duration_ns && publish.max - publish.min == limits->duration_ns) ||
      w->used + w->count * TAPE_MESSAGE_HEADER_SIZE == limits->bytes) {
    return drain(w);
  }
  return TAPE_OK;
}

tape_status tape_writer_flush(tape_writer* const w) {
  if (!w) {
    return TAPE_INVALID;
  }
  if (drain(w) != TAPE_OK) {
    return w->status;
  }
  if (publish_segment(w) != TAPE_OK) {
    return w->status;
  }
  if (!flush_stream(w->sink.meta) || !flush_stream(w->sink.data) || !flush_stream(w->sink.index)) {
    w->status = TAPE_IO_ERROR;
  }
  return w->status;
}

tape_status tape_writer_close(tape_writer* const w) {
  if (!w) {
    return TAPE_INVALID;
  }
  const tape_status status = tape_writer_flush(w);
  destroy(w);
  return status;
}
