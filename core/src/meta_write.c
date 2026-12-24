#include "core/src/header.h"
#include "core/src/io_internal.h"
#include "core/src/meta_internal.h"

static tape_status encode_type(
    const tape_type_descriptor* const type,
    const tape_write_fn write,
    void* const context) {
  uint8_t prefix[META_RECORD_HEADER_SIZE + 8] = {META_TYPE};
  uint8_t name_size[4], schema_size[4];
  store_u32(
      prefix + 1,
      META_TYPE_FIXED + type->encoding.size + type->name.size + type->schema.size);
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

tape_status tape_meta_append_type(
    const tape_type_descriptor* const type,
    const tape_write_fn write,
    void* const context) {
  if (!write) {
    return TAPE_INVALID;
  }
  size_t size = 0;
  const tape_status status = meta_add_type_size(type, &size);
  if (status != TAPE_OK) {
    return status;
  }
  return encode_type(type, write, context);
}

static tape_status encode_topic(
    const tape_topic_descriptor* const topic,
    const tape_write_fn write,
    void* const context) {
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

tape_status tape_meta_append_topic(
    const tape_topic_descriptor* const topic,
    const tape_write_fn write,
    void* const context) {
  if (!write) {
    return TAPE_INVALID;
  }
  size_t size = 0;
  const tape_status status = meta_add_topic_size(topic, &size);
  if (status != TAPE_OK) {
    return status;
  }
  return encode_topic(topic, write, context);
}

// All sizes and references have been checked before the first write.
static tape_status encode(
    const tape_meta* const meta,
    const tape_write_fn write,
    void* const context) {
  const tape_status header_status = write_header(META_MAGIC, meta->uuid, write, context);
  if (header_status != TAPE_OK) {
    return header_status;
  }

  for (size_t i = 0; i < meta->type_count; ++i) {
    const tape_status status = encode_type(&meta->types[i], write, context);
    if (status != TAPE_OK) {
      return status;
    }
  }

  for (size_t i = 0; i < meta->topic_count; ++i) {
    const tape_status status = encode_topic(&meta->topics[i], write, context);
    if (status != TAPE_OK) {
      return status;
    }
  }
  return TAPE_OK;
}

tape_status tape_meta_write_stream(
    const tape_meta* const meta,
    const tape_write_fn write,
    void* const context) {
  if (!write) {
    return TAPE_INVALID;
  }
  const tape_status status = meta_validate(meta);
  if (status != TAPE_OK) {
    return status;
  }
  return encode(meta, write, context);
}
