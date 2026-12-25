#include "core/src/meta/reader.h"
#include "core/src/array.h"
#include "core/src/header.h"
#include "core/src/string.h"

#include <stdlib.h>
#include <string.h>

static tape_status read_type(const tape_bytes_view record, tape_meta* const meta) {
  meta_type_record_header header;
  if (record.size < sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  memcpy(&header, record.data, sizeof(header));
  const uint64_t strings_size =
      (uint64_t)header.encoding_size + header.name_size + header.schema_size;
  if (strings_size != record.size - sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  const char* const strings = (const char*)record.data + sizeof(header);
  const tape_string_view encoding = {strings, header.encoding_size};
  const tape_string_view name = {encoding.data + encoding.size, header.name_size};
  const tape_bytes_view schema = {(const uint8_t*)name.data + name.size, header.schema_size};
  if (header.id != meta->type_count
      || !encoding.size
      || !name.size
      || memchr(encoding.data, 0, encoding.size)) {
    return TAPE_CORRUPTED;
  }

  tape_type_descriptor* const types =
      realloc_array(meta->types, meta->type_count + 1, sizeof(tape_type_descriptor));
  if (!types) {
    return TAPE_NO_MEMORY;
  }
  meta->types = types;

  const tape_type_descriptor type = {
      .id = header.id,
      .name = copy_string(name),
      .encoding = copy_string(encoding),
      .schema = copy_bytes(schema),
  };
  if (!type.name.data || !type.encoding.data || (schema.size && !type.schema.data)) {
    tape_type_free(&type);
    return TAPE_NO_MEMORY;
  }
  types[meta->type_count++] = type;
  return TAPE_OK;
}

static tape_status read_topic(const tape_bytes_view record, tape_meta* const meta) {
  meta_topic_record_header header;
  if (record.size < sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  memcpy(&header, record.data, sizeof(header));
  if (header.name_size != record.size - sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  const tape_string_view name = {
      (const char*)record.data + sizeof(header),
      header.name_size,
  };
  if (header.id != meta->topic_count
      || header.type_id >= meta->type_count
      || header.compression > TAPE_COMPRESSION_ZSTD
      || !name.size) {
    return TAPE_CORRUPTED;
  }

  tape_topic_descriptor* const topics =
      realloc_array(meta->topics, meta->topic_count + 1, sizeof(tape_topic_descriptor));
  if (!topics) {
    return TAPE_NO_MEMORY;
  }
  meta->topics = topics;

  const tape_topic_descriptor topic = {
      .id = header.id,
      .name = copy_string(name),
      .type_id = header.type_id,
      .compression = (tape_compression)header.compression,
  };
  if (!topic.name.data) {
    return TAPE_NO_MEMORY;
  }
  topics[meta->topic_count++] = topic;
  return TAPE_OK;
}

static tape_status read_records(tape_bytes_view cursor, tape_meta* const meta) {
  while (cursor.size) {
    meta_record_header header;
    if (cursor.size < sizeof(header)) {
      return TAPE_CORRUPTED;
    }
    memcpy(&header, cursor.data, sizeof(header));
    if (header.size > cursor.size - sizeof(header)) {
      return TAPE_CORRUPTED;
    }
    const tape_bytes_view record = {cursor.data, sizeof(header) + header.size};
    cursor.data += record.size;
    cursor.size -= record.size;

    tape_status status = TAPE_OK; // unknown kinds are skipped
    if (header.kind == META_TYPE) {
      status = read_type(record, meta);
    } else if (header.kind == META_TOPIC) {
      status = read_topic(record, meta);
    }
    if (status != TAPE_OK) {
      return status;
    }
  }
  return TAPE_OK;
}

tape_status tape_meta_read(const tape_input* const input, tape_meta* const out) {
  *out = (tape_meta){};
  if (input->size < sizeof(file_header)) {
    return TAPE_CORRUPTED;
  }
  if (input->size > SIZE_MAX) {
    return TAPE_TOO_LARGE;
  }
  const size_t size = (size_t)input->size;
  uint8_t* const bytes = malloc(size);
  if (!bytes) {
    return TAPE_NO_MEMORY;
  }
  tape_status status = tape_read_at(input, 0, bytes, size);
  if (status == TAPE_OK) {
    status = tape_read_header(META_MAGIC, (tape_bytes_view){bytes, size}, &out->uuid);
  }
  if (status == TAPE_OK) {
    const tape_bytes_view records = {
        bytes + sizeof(file_header),
        size - sizeof(file_header),
    };
    status = read_records(records, out);
  }
  free(bytes);
  return status;
}
