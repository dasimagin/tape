#include "core/src/io_internal.h"
#include "core/src/meta_internal.h"

#include <string.h>

static tape_status encode_type(const tape_type_descriptor *type,
                               tape_write_fn write, void *context) {
  uint8_t prefix[META_RECORD_HEADER_SIZE + 8] = {META_TYPE};
  uint8_t name_size[4], schema_size[4];
  store_u32(prefix + 1, META_TYPE_FIXED + type->encoding.size +
                            type->name.size + type->schema.size);
  store_u32(prefix + 5, type->id);
  store_u32(prefix + 9, type->encoding.size);
  store_u32(name_size, type->name.size);
  store_u32(schema_size, type->schema.size);
  if (!send_all(write, context, prefix, sizeof prefix) ||
      !send_all(write, context, type->encoding.data, type->encoding.size) ||
      !send_all(write, context, name_size, sizeof name_size) ||
      !send_all(write, context, type->name.data, type->name.size) ||
      !send_all(write, context, schema_size, sizeof schema_size) ||
      !send_all(write, context, type->schema.data, type->schema.size)) {
    return TAPE_IO_ERROR;
  }
  return TAPE_OK;
}

tape_status tape_meta_append_type(const tape_type_descriptor *type,
                                  tape_write_fn write, void *context) {
  if (!write) {
    return TAPE_INVALID;
  }
  size_t size = 0;
  tape_status status = meta_add_type_size(type, &size);
  if (status != TAPE_OK) {
    return status;
  }
  return encode_type(type, write, context);
}

static tape_status encode_topic(const tape_topic_descriptor *topic,
                                tape_write_fn write, void *context) {
  uint8_t prefix[META_RECORD_HEADER_SIZE + META_TOPIC_FIXED] = {META_TOPIC};
  store_u32(prefix + 1, META_TOPIC_FIXED + topic->name.size);
  store_u32(prefix + 5, topic->id);
  store_u32(prefix + 9, topic->type_id);
  store_u16(prefix + 13, topic->compression);
  store_u32(prefix + 15, topic->name.size);
  if (!send_all(write, context, prefix, sizeof prefix) ||
      !send_all(write, context, topic->name.data, topic->name.size)) {
    return TAPE_IO_ERROR;
  }
  return TAPE_OK;
}

tape_status tape_meta_append_topic(const tape_topic_descriptor *topic,
                                   tape_write_fn write, void *context) {
  if (!write) {
    return TAPE_INVALID;
  }
  size_t size = 0;
  tape_status status = meta_add_topic_size(topic, &size);
  if (status != TAPE_OK) {
    return status;
  }
  return encode_topic(topic, write, context);
}

tape_status tape_meta_append_segment(const tape_index_segment *s,
                                     tape_write_fn write, void *context) {
  if (!write || !valid_segment(s)) {
    return TAPE_INVALID;
  }
  uint8_t record[META_RECORD_HEADER_SIZE + META_SEGMENT_SIZE] = {
      META_INDEX_SEGMENT};
  store_u32(record + 1, META_SEGMENT_SIZE);
  uint8_t *p = record + META_RECORD_HEADER_SIZE;
  store_u32(p, s->topic_id);
  store_u64(p + 4, s->offset);
  store_u64(p + 12, s->length);
  store_u64(p + 20, s->publish.min);
  store_u64(p + 28, s->publish.max);
  store_u64(p + 36, s->source.min);
  store_u64(p + 44, s->source.max);
  return send_all(write, context, record, sizeof record) ? TAPE_OK
                                                         : TAPE_IO_ERROR;
}

// All sizes and references have been checked before the first write.
static tape_status encode(const tape_meta *meta, tape_write_fn write,
                          void *context) {
  if (!send_all(write, context, meta->uuid.bytes, sizeof meta->uuid.bytes)) {
    return TAPE_IO_ERROR;
  }

  for (size_t i = 0; i < meta->type_count; ++i) {
    tape_status status = encode_type(&meta->types[i], write, context);
    if (status != TAPE_OK) {
      return status;
    }
  }

  for (size_t i = 0; i < meta->topic_count; ++i) {
    tape_status status = encode_topic(&meta->topics[i], write, context);
    if (status != TAPE_OK) {
      return status;
    }
  }
  for (size_t i = 0; i < meta->index_segment_count; ++i) {
    tape_status status =
        tape_meta_append_segment(&meta->index_segments[i], write, context);
    if (status != TAPE_OK) {
      return status;
    }
  }
  return TAPE_OK;
}

static size_t copy_bytes(void *context, const uint8_t *data, size_t size) {
  uint8_t **cursor = context;
  memcpy(*cursor, data, size);
  *cursor += size;
  return size;
}

tape_status tape_meta_write_buffer(const tape_meta *meta, uint8_t *data,
                                   size_t capacity, size_t *written) {
  if (!written) {
    return TAPE_INVALID;
  }
  *written = 0;
  size_t size;
  tape_status status = meta_validate(meta, &size);
  if (status != TAPE_OK) {
    return status;
  }
  if (capacity < size) {
    return TAPE_NO_SPACE;
  }
  if (!data) {
    return TAPE_INVALID;
  }
  status = encode(meta, copy_bytes, &data);
  if (status == TAPE_OK) {
    *written = size;
  }
  return status;
}

tape_status tape_meta_write_stream(const tape_meta *meta, tape_write_fn write,
                                   void *context) {
  if (!write) {
    return TAPE_INVALID;
  }
  size_t size;
  tape_status status = meta_validate(meta, &size);
  if (status != TAPE_OK) {
    return status;
  }
  return encode(meta, write, context);
}
