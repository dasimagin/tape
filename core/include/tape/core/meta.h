#pragma once

#include <tape/core/common.h>

typedef uint32_t tape_type_id;

typedef struct {
  tape_type_id id;
  tape_string_view name;
  tape_string_view encoding; // defaults to "raw" on write
  tape_bytes_view schema;    // empty if omitted
} tape_type_descriptor;

typedef enum : uint16_t {
  TAPE_COMPRESSION_NONE = 0,
  TAPE_COMPRESSION_LZ4 = 1,
  TAPE_COMPRESSION_ZSTD = 2,
} tape_compression;

typedef struct {
  tape_topic_id id;
  tape_string_view name;
  tape_type_id type_id;
  tape_compression compression;
} tape_topic_descriptor;

typedef struct {
  const tape_topic_descriptor *data;
  size_t size;
} tape_topic_view;

typedef struct {
  const tape_type_descriptor *data;
  size_t size;
} tape_type_view;
