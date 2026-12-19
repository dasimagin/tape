#pragma once

#include <tape/common.h>
#include <tape/uuid.h>

typedef uint32_t tape_type_id;

typedef struct {
  tape_type_id id;
  tape_string name;
  tape_string encoding; // defaults to "raw" on write
  tape_bytes schema;    // empty if omitted
} tape_type_descriptor;

typedef enum : uint16_t {
  TAPE_COMPRESSION_NONE = 0,
  TAPE_COMPRESSION_LZ4 = 1,
  TAPE_COMPRESSION_ZSTD = 2,
} tape_compression;

typedef struct {
  tape_topic_id id;
  tape_string name;
  tape_type_id type_id;
  tape_compression compression;
} tape_topic_descriptor;

// A run of complete index entries for one topic. Time bounds are inclusive.
// For each topic, segments cover a contiguous prefix of its index entries
// or are absent entirely.
typedef struct {
  tape_topic_id topic_id;
  uint64_t offset;
  uint64_t length;
  tape_time_range publish;
  tape_time_range source;
} tape_index_segment;

// All arrays and byte ranges are borrowed.
typedef struct {
  tape_uuid uuid; // shared recording identifier
  const tape_type_descriptor *types;
  size_t type_count;
  const tape_topic_descriptor *topics;
  size_t topic_count;
  const tape_index_segment *index_segments;
  size_t index_segment_count;
} tape_meta;
