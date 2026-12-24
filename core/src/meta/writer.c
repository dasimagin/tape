#include "core/src/meta/writer.h"
#include "core/src/array.h"
#include "core/src/header.h"
#include "core/src/string.h"

#include <stdlib.h>
#include <string.h>

static bool write_bytes(const tape_output output, const void* const data, const size_t size) {
  return send_all(output.write, output.context, data, size);
}

tape_status tape_meta_writer_open(
    const tape_uuid uuid,
    const tape_output output,
    tape_meta_writer* const out) {
  *out = (tape_meta_writer){.meta = {.uuid = uuid}, .output = output};
  return write_header(META_MAGIC, uuid, output.write, output.context);
}

static tape_status write_type(
    const tape_output output,
    const tape_type_descriptor* const type,
    const uint32_t payload_size) {
  const meta_type_record record = {
      .header = {.kind = META_TYPE, .size = payload_size},
      .id = type->id,
      .encoding_size = (uint32_t)type->encoding.size,
  };
  const uint32_t name_size = (uint32_t)type->name.size;
  const uint32_t schema_size = (uint32_t)type->schema.size;
  const bool written = write_bytes(output, &record, sizeof(record)) &&
                       write_bytes(output, type->encoding.data, type->encoding.size) &&
                       write_bytes(output, &name_size, sizeof(name_size)) &&
                       write_bytes(output, type->name.data, type->name.size) &&
                       write_bytes(output, &schema_size, sizeof(schema_size)) &&
                       write_bytes(output, type->schema.data, type->schema.size);
  return written ? TAPE_OK : TAPE_IO_ERROR;
}

tape_status tape_meta_writer_add_type(
    tape_meta_writer* const writer,
    const tape_string_view name,
    const tape_string_view encoding,
    const tape_bytes_view schema,
    tape_type_id* const id) {
  if (!valid_string(name) || !valid_string(encoding) || memchr(encoding.data, 0, encoding.size) ||
      (schema.size && !schema.data)) {
    return TAPE_INVALID;
  }
  // Subtract one part at a time so that the sum cannot overflow.
  constexpr size_t FIXED_SIZE =
      sizeof(meta_type_record) - sizeof(meta_record_header) + 2 * sizeof(uint32_t);
  size_t available = UINT32_MAX - FIXED_SIZE;
  const size_t sizes[] = {encoding.size, name.size, schema.size};
  for (size_t i = 0; i < 3; ++i) {
    if (sizes[i] > available) {
      return TAPE_INVALID;
    }
    available -= sizes[i];
  }

  tape_meta* const meta = &writer->meta;
  for (size_t i = 0; i < meta->type_count; ++i) {
    const tape_type_descriptor* const type = &meta->types[i];
    if (same_string(type->name, name) && same_string(type->encoding, encoding) &&
        same_bytes(type->schema, schema)) {
      *id = type->id;
      return TAPE_ALREADY_EXISTS;
    }
  }

  tape_type_descriptor* const types =
      add_slot(meta->types, meta->type_count, sizeof(tape_type_descriptor));
  if (!types) {
    return TAPE_NO_MEMORY;
  }
  meta->types = types;

  // One allocation holds the name, the encoding and the schema.
  char* const copy = malloc(name.size + encoding.size + schema.size);
  if (!copy) {
    return TAPE_NO_MEMORY;
  }
  char* const encoding_copy = copy + name.size;
  char* const schema_copy = encoding_copy + encoding.size;
  memcpy(copy, name.data, name.size);
  memcpy(encoding_copy, encoding.data, encoding.size);
  if (schema.size) {
    memcpy(schema_copy, schema.data, schema.size);
  }
  const tape_type_descriptor type = {
      .id = (tape_type_id)meta->type_count,
      .name = {copy, name.size},
      .encoding = {encoding_copy, encoding.size},
      .schema = {schema.size ? (const uint8_t*)schema_copy : nullptr, schema.size},
  };
  const tape_status status = write_type(writer->output, &type, UINT32_MAX - (uint32_t)available);
  if (status != TAPE_OK) {
    free(copy);
    return status;
  }
  types[meta->type_count++] = type;
  *id = type.id;
  return TAPE_OK;
}

static tape_status write_topic(const tape_output output, const tape_topic_descriptor* const topic) {
  const meta_topic_record record = {
      .header =
          {
              .kind = META_TOPIC,
              .size = (uint32_t)(sizeof(record) - sizeof(record.header) + topic->name.size),
          },
      .id = topic->id,
      .type_id = topic->type_id,
      .compression = topic->compression,
      .name_size = (uint32_t)topic->name.size,
  };
  const bool written = write_bytes(output, &record, sizeof(record)) &&
                       write_bytes(output, topic->name.data, topic->name.size);
  return written ? TAPE_OK : TAPE_IO_ERROR;
}

tape_status tape_meta_writer_add_topic(
    tape_meta_writer* const writer,
    const tape_string_view name,
    const tape_type_id type_id,
    const tape_compression compression,
    tape_topic_id* const id) {
  tape_meta* const meta = &writer->meta;
  constexpr size_t FIXED_SIZE = sizeof(meta_topic_record) - sizeof(meta_record_header);
  if (!valid_string(name) || name.size > UINT32_MAX - FIXED_SIZE || type_id >= meta->type_count ||
      compression > TAPE_COMPRESSION_ZSTD) {
    return TAPE_INVALID;
  }
  for (size_t i = 0; i < meta->topic_count; ++i) {
    if (same_string(meta->topics[i].name, name)) {
      *id = meta->topics[i].id;
      return TAPE_ALREADY_EXISTS;
    }
  }

  tape_topic_descriptor* const topics =
      add_slot(meta->topics, meta->topic_count, sizeof(tape_topic_descriptor));
  if (!topics) {
    return TAPE_NO_MEMORY;
  }
  meta->topics = topics;

  char* const copy = malloc(name.size);
  if (!copy) {
    return TAPE_NO_MEMORY;
  }
  memcpy(copy, name.data, name.size);
  const tape_topic_descriptor topic = {
      .id = (tape_topic_id)meta->topic_count,
      .name = {copy, name.size},
      .type_id = type_id,
      .compression = compression,
  };
  const tape_status status = write_topic(writer->output, &topic);
  if (status != TAPE_OK) {
    free(copy);
    return status;
  }
  topics[meta->topic_count++] = topic;
  *id = topic.id;
  return TAPE_OK;
}

void tape_meta_writer_close(tape_meta_writer* const writer) {
  tape_meta* const meta = &writer->meta;
  for (size_t i = 0; i < meta->type_count; ++i) {
    free((void*)meta->types[i].name.data);
  }
  for (size_t i = 0; i < meta->topic_count; ++i) {
    free((void*)meta->topics[i].name.data);
  }
  free(meta->types);
  free(meta->topics);
  *writer = (tape_meta_writer){};
}
