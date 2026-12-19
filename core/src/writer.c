#include "core/src/data.h"
#include "core/src/meta_internal.h"
#include <tape/tape.h>

#include <stdlib.h>
#include <string.h>

struct tape_writer {
  tape_sink meta_sink, index_sink, data_sink;
  tape_meta meta;
  tape_topic_descriptor *topics;
  tape_type_descriptor *types;
  tape_data_writer data;
  tape_status status;
  tape_writer_options options;
  tape_index_segment segment;
  uint64_t index_offset;
  tape_topic_id topic;
  tape_time_range publish;
  tape_message *messages;
  size_t count, capacity;
  uint8_t *payload;
  size_t used, allocated;
};

static bool flush_sink(tape_sink sink) {
  return !sink.flush || sink.flush(sink.context);
}

static void destroy(tape_writer *w) {
  tape_data_writer_close(&w->data);
  for (size_t i = 0; i < w->meta.topic_count; ++i) {
    free((void *)w->topics[i].name.data);
  }
  for (size_t i = 0; i < w->meta.type_count; ++i) {
    free((void *)w->types[i].name.data);
  }
  free(w->types);
  free(w->topics);
  free(w->messages);
  free(w->payload);
  free(w);
}

tape_status tape_writer_open(tape_uuid uuid, tape_sink meta, tape_sink index,
                             tape_sink data, tape_writer_options options,
                             tape_writer **out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!tape_uuid_is_valid(uuid) || !options.chunk.bytes || !meta.write ||
      !index.write || !data.write) {
    return TAPE_INVALID;
  }
  tape_writer *w = calloc(1, sizeof *w);
  if (!w) {
    return TAPE_NO_MEMORY;
  }
  w->meta.uuid = uuid;
  // Index entries have a fixed size. A segment holds at least one entry.
  if (options.segment.bytes) {
    size_t entries = options.segment.bytes / TAPE_INDEX_ENTRY_SIZE;
    if (!entries) {
      entries = 1;
    }
    if (!options.segment.count || entries < options.segment.count) {
      options.segment.count = entries;
    }
  }
  w->options = options;
  w->index_offset = sizeof(tape_uuid);
  w->meta_sink = meta;
  w->index_sink = index;
  w->data_sink = data;
  tape_index empty = {.uuid = uuid};
  tape_status status =
      tape_meta_write_stream(&w->meta, meta.write, meta.context);
  if (status == TAPE_OK) {
    status =
        tape_data_write_stream(&w->meta, data.write, data.context, &w->data);
  }
  if (status == TAPE_OK) {
    status = tape_index_write_stream(&empty, index.write, index.context);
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

static bool same_string(tape_string_view a, tape_string_view b) {
  return a.size == b.size && !memcmp(a.data, b.data, a.size);
}

tape_status tape_writer_add_type(tape_writer *w, tape_string_view name,
                                 tape_string_view encoding,
                                 tape_bytes_view schema, tape_type_id *id) {
  if (!w || !id) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  if (!encoding.size) {
    encoding = (tape_string_view){"raw", 3};
  }
  tape_type_descriptor type = {
      .name = name, .encoding = encoding, .schema = schema};
  size_t size = 0;
  tape_status status = meta_add_type_size(&type, &size);
  if (status != TAPE_OK) {
    return status;
  }
  size_t n = w->meta.type_count;
  for (size_t i = 0; i < n; ++i) {
    const tape_type_descriptor *t = &w->types[i];
    if (same_string(t->encoding, encoding) && same_string(t->name, name) &&
        t->schema.size == schema.size &&
        (!t->schema.size ||
         !memcmp(t->schema.data, schema.data, t->schema.size))) {
      *id = t->id;
      return TAPE_ALREADY_EXISTS;
    }
  }
  if (n >= UINT32_MAX || n >= SIZE_MAX / sizeof *w->types) {
    return TAPE_OVERFLOW;
  }
  tape_type_descriptor *types = realloc(w->types, (n + 1) * sizeof *types);
  if (!types) {
    return TAPE_NO_MEMORY;
  }
  w->meta.types = w->types = types;
  char *copy = malloc(name.size + encoding.size + schema.size);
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
    uint8_t *data = (uint8_t *)copy + name.size + encoding.size;
    memcpy(data, schema.data, schema.size);
    type.schema.data = data;
  }
  status =
      tape_meta_append_type(&type, w->meta_sink.write, w->meta_sink.context);
  if (status != TAPE_OK) {
    free(copy);
    return w->status = status;
  }
  types[n] = type;
  w->meta.type_count++;
  *id = type.id;
  return TAPE_OK;
}

tape_status tape_writer_add_topic(tape_writer *w, tape_string_view name,
                                  tape_type_id type_id,
                                  tape_compression compression,
                                  tape_topic_id *id) {
  if (!w || !id || type_id >= w->meta.type_count) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  size_t n = w->meta.topic_count;
  if (n >= UINT32_MAX || n >= SIZE_MAX / sizeof *w->topics) {
    return TAPE_OVERFLOW;
  }
  tape_topic_descriptor topic = {.id = (tape_topic_id)n,
                                 .name = name,
                                 .type_id = type_id,
                                 .compression = compression};
  size_t size = 0;
  tape_status status = meta_add_topic_size(&topic, &size);
  if (status != TAPE_OK) {
    return status;
  }
  for (size_t i = 0; i < n; ++i) {
    if (same_string(name, w->topics[i].name)) {
      return TAPE_INVALID;
    }
  }

  tape_topic_descriptor *topics = realloc(w->topics, (n + 1) * sizeof *topics);
  if (!topics) {
    return TAPE_NO_MEMORY;
  }
  w->meta.topics = w->topics = topics;
  char *copy = malloc(name.size);
  if (!copy) {
    return TAPE_NO_MEMORY;
  }
  memcpy(copy, name.data, name.size);
  topic.name.data = copy;
  status =
      tape_meta_append_topic(&topic, w->meta_sink.write, w->meta_sink.context);
  if (status != TAPE_OK) {
    free(copy);
    return w->status = status;
  }
  topics[n] = topic;
  w->meta.topic_count++;
  *id = topic.id;
  return TAPE_OK;
}

static tape_status publish_segment(tape_writer *w) {
  if (!w->segment.length) {
    return TAPE_OK;
  }
  tape_status status = tape_meta_append_segment(&w->segment, w->meta_sink.write,
                                                w->meta_sink.context);
  if (status == TAPE_OK && !flush_sink(w->meta_sink)) {
    status = TAPE_IO_ERROR;
  }
  w->segment.length = 0;
  return w->status = status;
}

static void extend(tape_time_range *range, tape_time_range next) {
  if (next.min < range->min) {
    range->min = next.min;
  }
  if (next.max > range->max) {
    range->max = next.max;
  }
}

static tape_status commit(tape_writer *w, const tape_message *messages,
                          size_t count) {
  if (w->index_offset > UINT64_MAX - TAPE_INDEX_ENTRY_SIZE) {
    return w->status = TAPE_OVERFLOW;
  }
  // Close short runs before committing the next topic's first entry.
  if (w->segment.length && w->segment.topic_id != w->topic &&
      publish_segment(w) != TAPE_OK) {
    return w->status;
  }
  tape_chunk_descriptor entry;
  tape_status status =
      tape_data_append_chunk(&w->data, w->topic, messages, count, &entry);
  if (status != TAPE_OK) {
    return w->status = status;
  }
  if (!flush_sink(w->meta_sink) || !flush_sink(w->data_sink)) {
    return w->status = TAPE_IO_ERROR;
  }
  status = tape_index_append_entry(&entry, w->index_sink.write,
                                   w->index_sink.context);
  if (status != TAPE_OK) {
    return w->status = status;
  }
  if (!flush_sink(w->index_sink)) {
    return w->status = TAPE_IO_ERROR;
  }
  uint64_t offset = w->index_offset;
  w->index_offset += TAPE_INDEX_ENTRY_SIZE;
  const tape_block_limits *limits = &w->options.segment;
  if (!limits->count && !limits->duration_ns) {
    return TAPE_OK;
  }

  tape_index_segment *s = &w->segment;
  if (s->length && limits->duration_ns) {
    tape_time_range combined = s->publish;
    extend(&combined, entry.publish);
    if (combined.max - combined.min > limits->duration_ns &&
        publish_segment(w) != TAPE_OK) {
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
      (limits->duration_ns &&
       s->publish.max - s->publish.min >= limits->duration_ns)) {
    return publish_segment(w);
  }
  return TAPE_OK;
}

static tape_status drain(tape_writer *w) {
  if (w->status != TAPE_OK || !w->count) {
    return w->status;
  }
  // Resolve pointers only after the payload buffer has stopped growing.
  size_t offset = 0;
  for (size_t i = 0; i < w->count; ++i) {
    tape_bytes_view *p = &w->messages[i].payload;
    p->data = p->size ? w->payload + offset : nullptr;
    offset += p->size;
  }
  tape_status status = commit(w, w->messages, w->count);
  w->count = w->used = 0;
  return status;
}

tape_status tape_writer_write(tape_writer *w, tape_topic_id topic,
                              tape_message message) {
  if (!w || topic >= w->meta.topic_count ||
      (message.payload.size && !message.payload.data)) {
    return TAPE_INVALID;
  }
  if (w->status != TAPE_OK) {
    return w->status;
  }
  if (message.payload.size > SIZE_MAX - TAPE_MESSAGE_HEADER_SIZE) {
    return TAPE_OVERFLOW;
  }
  size_t size = TAPE_MESSAGE_HEADER_SIZE + message.payload.size;
  const tape_block_limits *limits = &w->options.chunk;
  size_t pending = w->used + w->count * TAPE_MESSAGE_HEADER_SIZE;
  tape_time_range publish = {message.publish_ts, message.publish_ts};
  if (w->count) {
    if (limits->duration_ns) {
      extend(&publish, w->publish);
    }
    if (topic != w->topic || size > limits->bytes - pending ||
        (limits->duration_ns &&
         publish.max - publish.min > limits->duration_ns)) {
      if (drain(w) != TAPE_OK) {
        return w->status;
      }
      publish = (tape_time_range){message.publish_ts, message.publish_ts};
    }
  }
  w->topic = topic;
  if (size >= limits->bytes) {
    return commit(w, &message, 1);
  }
  if (w->count == w->capacity) {
    if (w->capacity > SIZE_MAX / sizeof *w->messages / 2) {
      return TAPE_OVERFLOW;
    }
    size_t capacity = w->capacity ? 2 * w->capacity : 16;
    void *next = realloc(w->messages, capacity * sizeof *w->messages);
    if (!next) {
      return TAPE_NO_MEMORY;
    }
    w->messages = next;
    w->capacity = capacity;
  }
  size_t need = w->used + message.payload.size;
  if (need > w->allocated) {
    size_t capacity = need > limits->bytes / 2 ? limits->bytes : 2 * need;
    void *next = realloc(w->payload, capacity);
    if (!next) {
      return TAPE_NO_MEMORY;
    }
    w->payload = next;
    w->allocated = capacity;
  }
  if (message.payload.size) {
    memcpy(w->payload + w->used, message.payload.data, message.payload.size);
  }
  w->used = need;
  message.payload.data = nullptr;
  w->messages[w->count++] = message;
  w->publish = publish;
  if (w->count == limits->count ||
      (limits->duration_ns &&
       publish.max - publish.min == limits->duration_ns) ||
      w->used + w->count * TAPE_MESSAGE_HEADER_SIZE == limits->bytes) {
    return drain(w);
  }
  return TAPE_OK;
}

tape_status tape_writer_flush(tape_writer *w) {
  if (!w) {
    return TAPE_INVALID;
  }
  if (drain(w) != TAPE_OK) {
    return w->status;
  }
  if (publish_segment(w) != TAPE_OK) {
    return w->status;
  }
  if (!flush_sink(w->meta_sink) || !flush_sink(w->data_sink) ||
      !flush_sink(w->index_sink)) {
    w->status = TAPE_IO_ERROR;
  }
  return w->status;
}

tape_status tape_writer_close(tape_writer *w) {
  if (!w) {
    return TAPE_INVALID;
  }
  tape_status status = tape_writer_flush(w);
  if (status == TAPE_OK) {
    status = tape_index_append_stop(w->index_sink.write, w->index_sink.context);
  }
  if (status == TAPE_OK && !flush_sink(w->index_sink)) {
    status = TAPE_IO_ERROR;
  }
  destroy(w);
  return status;
}
