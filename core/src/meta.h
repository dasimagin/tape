#pragma once

#include "core/src/common.h"
#include <tape/core/meta.h>
#include <tape/core/uuid.h>

// All arrays and byte ranges are borrowed.
typedef struct {
  tape_uuid uuid; // shared recording identifier
  const tape_type_descriptor* types;
  size_t type_count;
  const tape_topic_descriptor* topics;
  size_t topic_count;
} tape_meta;

#ifdef __cplusplus
extern "C" {
#endif

// On success, release *out with tape_meta_free. On failure, *out is null.
// The buffer must remain alive and unchanged until the result is released.
[[nodiscard]] tape_status tape_meta_read_buffer(
    const tape_bytes_view buffer,
    const tape_meta** const out);
void tape_meta_free(const tape_meta* const meta);

[[nodiscard]] tape_status tape_meta_write_stream(
    const tape_meta* const meta,
    const tape_write_fn write,
    void* const context);

// Append one record at EOF after writing the file header. Schema bytes are
// part of the type record. The caller ensures uniqueness and references.
// No prior bytes are read.
[[nodiscard]] tape_status tape_meta_append_type(
    const tape_type_descriptor* const type,
    const tape_write_fn write,
    void* const context);
[[nodiscard]] tape_status tape_meta_append_topic(
    const tape_topic_descriptor* const topic,
    const tape_write_fn write,
    void* const context);

#ifdef __cplusplus
}
#endif
