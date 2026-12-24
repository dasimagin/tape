#pragma once

#include "core/src/common.h"
#include "core/src/header.h"
#include <tape/core/meta.h>
#include <tape/core/uuid.h>

#include <stdlib.h>

constexpr uint8_t META_MAGIC[] = u8"\x89TAPE_META\r\n";

static_assert(sizeof(META_MAGIC) == MAGIC_SIZE + 1);

// Types and topics of one recording. An ID is an index in its array.
typedef struct {
  tape_uuid uuid;
  tape_type_descriptor* types;
  size_t type_count;
  tape_topic_descriptor* topics;
  size_t topic_count;
} tape_meta;

static inline void tape_type_free(const tape_type_descriptor* const type) {
  free((void*)type->name.data);
  free((void*)type->encoding.data);
  free((void*)type->schema.data);
}

static inline void tape_meta_free(tape_meta* const meta) {
  for (size_t i = 0; i < meta->type_count; ++i) {
    tape_type_free(&meta->types[i]);
  }
  for (size_t i = 0; i < meta->topic_count; ++i) {
    free((void*)meta->topics[i].name.data);
  }
  free(meta->types);
  free(meta->topics);
  *meta = (tape_meta){};
}

typedef enum : uint8_t {
  META_TYPE = 1,
  META_TOPIC = 2,
} meta_record_kind;

typedef struct [[gnu::packed]] {
  meta_record_kind kind;
  uint32_t size; // payload bytes after this header
} meta_record_header;

static_assert(sizeof(meta_record_header) == 5);

// Followed by the encoding, the name and the schema.
typedef struct [[gnu::packed]] {
  meta_record_header header;
  uint32_t id;
  uint32_t encoding_size;
  uint32_t name_size;
  uint32_t schema_size;
} meta_type_record_header;

static_assert(sizeof(meta_type_record_header) == 21);

// Followed by the name.
typedef struct [[gnu::packed]] {
  meta_record_header header;
  uint32_t id;
  uint32_t type_id;
  uint16_t compression;
  uint32_t name_size;
} meta_topic_record_header;

static_assert(sizeof(meta_topic_record_header) == 19);
