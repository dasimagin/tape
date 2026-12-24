#include "core/src/meta/reader.h"
#include "core/src/array.h"
#include "core/src/header.h"

#include <stdlib.h>
#include <string.h>

// Both functions take bytes from the front of the cursor.
static bool take_copy(tape_bytes_view* const cursor, void* const out, const size_t size) {
  if (size > cursor->size) {
    return false;
  }
  memcpy(out, cursor->data, size);
  cursor->data += size;
  cursor->size -= size;
  return true;
}

static bool take_view(
    tape_bytes_view* const cursor,
    tape_bytes_view* const out,
    const size_t size) {
  if (size > cursor->size) {
    return false;
  }
  *out = (tape_bytes_view){size ? cursor->data : nullptr, size};
  cursor->data += size;
  cursor->size -= size;
  return true;
}

static tape_string_view to_string(const tape_bytes_view bytes) {
  return (tape_string_view){(const char*)bytes.data, bytes.size};
}

static tape_status read_type(tape_bytes_view cursor, tape_meta* const meta) {
  meta_type_record record;
  uint32_t name_size;
  uint32_t schema_size;
  tape_bytes_view encoding;
  tape_bytes_view name;
  tape_bytes_view schema;
  const bool complete = take_copy(&cursor, &record, sizeof(record)) &&
                        take_view(&cursor, &encoding, record.encoding_size) &&
                        take_copy(&cursor, &name_size, sizeof(name_size)) &&
                        take_view(&cursor, &name, name_size) &&
                        take_copy(&cursor, &schema_size, sizeof(schema_size)) &&
                        take_view(&cursor, &schema, schema_size) && !cursor.size;
  if (!complete || record.id != meta->type_count || !encoding.size || !name.size ||
      memchr(encoding.data, 0, encoding.size)) {
    return TAPE_CORRUPTED;
  }

  tape_type_descriptor* const types =
      add_slot(meta->types, meta->type_count, sizeof(tape_type_descriptor));
  if (!types) {
    return TAPE_NO_MEMORY;
  }
  meta->types = types;
  types[meta->type_count++] = (tape_type_descriptor){
      .id = record.id,
      .name = to_string(name),
      .encoding = to_string(encoding),
      .schema = schema,
  };
  return TAPE_OK;
}

static tape_status read_topic(tape_bytes_view cursor, tape_meta* const meta) {
  meta_topic_record record;
  tape_bytes_view name;
  const bool complete = take_copy(&cursor, &record, sizeof(record)) &&
                        take_view(&cursor, &name, record.name_size) && !cursor.size;
  if (!complete || record.id != meta->topic_count || record.type_id >= meta->type_count ||
      record.compression > TAPE_COMPRESSION_ZSTD || !name.size) {
    return TAPE_CORRUPTED;
  }

  tape_topic_descriptor* const topics =
      add_slot(meta->topics, meta->topic_count, sizeof(tape_topic_descriptor));
  if (!topics) {
    return TAPE_NO_MEMORY;
  }
  meta->topics = topics;
  topics[meta->topic_count++] = (tape_topic_descriptor){
      .id = record.id,
      .name = to_string(name),
      .type_id = record.type_id,
      .compression = (tape_compression)record.compression,
  };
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

tape_status tape_meta_reader_open(const tape_input* const input, tape_meta_reader* const out) {
  *out = (tape_meta_reader){};
  if (input->size < sizeof(file_header)) {
    return TAPE_CORRUPTED;
  }
  if (input->size > SIZE_MAX) {
    return TAPE_TOO_LARGE;
  }
  const size_t size = (size_t)input->size;
  out->bytes = malloc(size);
  if (!out->bytes) {
    return TAPE_NO_MEMORY;
  }
  tape_status status = read_at(input, 0, out->bytes, size);
  if (status != TAPE_OK) {
    return status;
  }
  status = read_header(META_MAGIC, (tape_bytes_view){out->bytes, size}, &out->meta.uuid);
  if (status != TAPE_OK) {
    return status;
  }
  const tape_bytes_view records = {
      out->bytes + sizeof(file_header),
      size - sizeof(file_header),
  };
  return read_records(records, &out->meta);
}

void tape_meta_reader_close(tape_meta_reader* const reader) {
  free(reader->meta.types);
  free(reader->meta.topics);
  free(reader->bytes);
  *reader = (tape_meta_reader){};
}
