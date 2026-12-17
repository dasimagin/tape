#pragma once

#include <tape/common.h>

typedef uint32_t tape_type_id;

typedef enum : uint16_t {
    TAPE_ENCODING_RAW = 0,
    TAPE_ENCODING_FBS = 1,
    TAPE_ENCODING_PBF = 2,
} tape_encoding;

typedef struct {
    tape_type_id id;
    tape_string_view name;
    tape_encoding encoding;
    tape_bytes schema;  // Empty if omitted.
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
    tape_compression compression;  // Fixed for every chunk of this topic.
} tape_topic_descriptor;

// A run of complete index entries for one topic. Time bounds are inclusive.
typedef struct {
    tape_topic_id topic_id;
    uint64_t offset;
    uint64_t length;
    tape_time_range publish;
    tape_time_range source;
} tape_index_segment;

// All arrays and byte ranges are borrowed.
typedef struct {
    tape_uuid uuid;  // Caller-supplied UUIDv4.
    const tape_type_descriptor *types;
    size_t type_count;
    const tape_topic_descriptor *topics;
    size_t topic_count;
    const tape_index_segment *index_segments;
    size_t index_segment_count;
} tape_meta;
