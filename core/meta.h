#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/common.h"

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

typedef tape_status (*tape_range_fn)(void *context, uint64_t offset, uint64_t length);

#ifdef __cplusplus
extern "C" {
#endif

// On success, release *out with tape_meta_free. On failure, *out is null.
// The buffer must remain alive and unchanged until the result is released.
[[nodiscard]] tape_status tape_meta_read_buffer(tape_bytes buffer, const tape_meta **out);
[[nodiscard]] tape_status tape_meta_read_stream(tape_read_fn read, void *context,
                                               const tape_meta **out);
// Allow EOF inside the last record after a complete file header.
[[nodiscard]] tape_status tape_meta_read_buffer_prefix(tape_bytes buffer, const tape_meta **out);
[[nodiscard]] tape_status tape_meta_read_stream_prefix(tape_read_fn read, void *context,
                                                      const tape_meta **out);
void tape_meta_free(const tape_meta *meta);

[[nodiscard]] tape_status tape_meta_encoded_size(const tape_meta *meta, size_t *size);
// The destination must not overlap the input. A short buffer stays unchanged.
[[nodiscard]] tape_status tape_meta_write_buffer(const tape_meta *meta, uint8_t *data,
                                               size_t capacity, size_t *written);
[[nodiscard]] tape_status tape_meta_write_stream(const tape_meta *meta,
                                               tape_write_fn write, void *context);

// Append one record at EOF after writing the UUID header. Schema bytes are
// part of the type record. The caller ensures uniqueness, references and
// segment order across records. No previously written bytes are read.
[[nodiscard]] tape_status tape_meta_append_type(const tape_type_descriptor *type,
                                               tape_write_fn write, void *context);
[[nodiscard]] tape_status tape_meta_append_topic(const tape_topic_descriptor *topic,
                                                tape_write_fn write, void *context);
[[nodiscard]] tape_status tape_meta_append_segment(const tape_index_segment *segment,
                                                  tape_write_fn write, void *context);

// For decoded metadata, visit candidate byte ranges in order, including gaps.
// index_size includes the UUID header. Returned ranges exclude it.
[[nodiscard]] tape_status tape_meta_plan_index_read(const tape_meta *meta, uint64_t index_size,
                                                   tape_topic_id topic, tape_timeline timeline,
                                                   tape_time_range time, tape_range_fn visit,
                                                   void *context);

#ifdef __cplusplus
}
#endif
