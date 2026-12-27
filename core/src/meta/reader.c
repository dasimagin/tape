#include "core/src/meta/reader.h"
#include "core/src/array.h"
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

static tape_status read_record(const tape_bytes_view record, tape_meta* const meta) {
  meta_record_header header;
  memcpy(&header, record.data, sizeof(header));
  if (header.kind == META_TYPE) {
    return read_type(record, meta);
  }
  if (header.kind == META_TOPIC) {
    return read_topic(record, meta);
  }
  return TAPE_OK; // unknown kinds are skipped
}

// Get the size of the record at the start of bytes, or of its header while the header is cut.
static uint64_t record_size(const tape_bytes_view bytes) {
  meta_record_header header;
  if (bytes.size < sizeof(header)) {
    return sizeof(header);
  }
  memcpy(&header, bytes.data, sizeof(header));
  return (uint64_t)sizeof(header) + header.size;
}

static bool is_complete(const tape_bytes_view bytes) {
  return bytes.size >= sizeof(meta_record_header) && bytes.size >= record_size(bytes);
}

tape_status tape_meta_reader_open(tape_meta_reader** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = calloc(1, sizeof(**out));
  return *out ? TAPE_OK : TAPE_NO_MEMORY;
}

tape_status tape_meta_reader_push(tape_meta_reader* const reader, const tape_bytes_view bytes) {
  if (!reader || (bytes.size && !bytes.data)) {
    return TAPE_INVALID;
  }
  tape_buffer* const tail = &reader->tail;
  tape_bytes_view rest = bytes;
  while (rest.size) {
    size_t used;
    tape_status status = TAPE_OK;
    if (!tail->size && is_complete(rest)) {
      used = (size_t)record_size(rest);
      status = read_record((tape_bytes_view){rest.data, used}, &reader->meta);
    } else {
      // The record is cut, complete its header and then its payload in the tail.
      const uint64_t missing = record_size((tape_bytes_view){tail->data, tail->size}) - tail->size;
      used = missing < rest.size ? (size_t)missing : rest.size;
      if (!tape_buffer_reserve(tail, tail->size + used)) {
        return TAPE_NO_MEMORY;
      }
      memcpy(tail->data + tail->size, rest.data, used);
      tail->size += used;
      const tape_bytes_view record = {tail->data, tail->size};
      if (is_complete(record)) {
        status = read_record(record, &reader->meta);
        tail->size = 0;
      }
    }
    if (status != TAPE_OK) {
      return status;
    }
    rest.data += used;
    rest.size -= used;
  }
  return TAPE_OK;
}

tape_status tape_meta_reader_finish(tape_meta_reader* const reader) {
  if (!reader) {
    return TAPE_INVALID;
  }
  return reader->tail.size ? TAPE_CORRUPTED : TAPE_OK;
}

tape_topic_view tape_meta_reader_topics(const tape_meta_reader* const reader) {
  if (!reader) {
    return (tape_topic_view){};
  }
  return (tape_topic_view){reader->meta.topics, reader->meta.topic_count};
}

tape_type_view tape_meta_reader_types(const tape_meta_reader* const reader) {
  if (!reader) {
    return (tape_type_view){};
  }
  return (tape_type_view){reader->meta.types, reader->meta.type_count};
}

void tape_meta_reader_close(tape_meta_reader* const reader) {
  if (!reader) {
    return;
  }
  tape_meta_free(&reader->meta);
  tape_buffer_free(&reader->tail);
  free(reader);
}
