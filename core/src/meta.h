#pragma once

#include "core/src/common.h"
#include <tape/core/meta.h>
#include <tape/core/uuid.h>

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
  const tape_type_descriptor* types;
  size_t type_count;
  const tape_topic_descriptor* topics;
  size_t topic_count;
  const tape_index_segment* index_segments;
  size_t index_segment_count;
} tape_meta;

typedef tape_status (
    *tape_range_fn)(void* const context, const uint64_t offset, const uint64_t length);

#ifdef __cplusplus
extern "C" {
#endif

// On success, release *out with tape_meta_free. On failure, *out is null.
// The buffer must remain alive and unchanged until the result is released.
[[nodiscard]] tape_status tape_meta_read_buffer(
    const tape_bytes_view buffer,
    const tape_meta** const out);
[[nodiscard]] tape_status tape_meta_read_stream(
    const tape_stream_read_fn read,
    void* const context,
    const tape_meta** const out);
// Allow EOF inside the last record after a complete file header.
[[nodiscard]] tape_status tape_meta_read_buffer_prefix(
    const tape_bytes_view buffer,
    const tape_meta** const out);
[[nodiscard]] tape_status tape_meta_read_stream_prefix(
    const tape_stream_read_fn read,
    void* const context,
    const tape_meta** const out);
void tape_meta_free(const tape_meta* const meta);

[[nodiscard]] tape_status tape_meta_encoded_size(const tape_meta* const meta, size_t* const size);
// The destination must not overlap the input. A short buffer stays unchanged.
[[nodiscard]] tape_status tape_meta_write_buffer(
    const tape_meta* const meta,
    uint8_t* data,
    const size_t capacity,
    size_t* const written);
[[nodiscard]] tape_status tape_meta_write_stream(
    const tape_meta* const meta,
    const tape_write_fn write,
    void* const context);

// Append one record at EOF after writing the UUID header. Schema bytes are
// part of the type record. The caller ensures uniqueness, references and
// segment order and per-topic prefix coverage. No prior bytes are read.
[[nodiscard]] tape_status tape_meta_append_type(
    const tape_type_descriptor* const type,
    const tape_write_fn write,
    void* const context);
[[nodiscard]] tape_status tape_meta_append_topic(
    const tape_topic_descriptor* const topic,
    const tape_write_fn write,
    void* const context);
[[nodiscard]] tape_status tape_meta_append_segment(
    const tape_index_segment* const segment,
    const tape_write_fn write,
    void* const context);

// Visit matching segments and any gaps beyond this topic's covered prefix.
// index_size includes the UUID header. Returned ranges exclude it.
[[nodiscard]] tape_status tape_meta_plan_index_read(
    const tape_meta* const meta,
    const uint64_t index_size,
    const tape_topic_id topic,
    const tape_timeline timeline,
    const tape_time_range time,
    const tape_range_fn visit,
    void* const context);

#ifdef __cplusplus
}
#endif
