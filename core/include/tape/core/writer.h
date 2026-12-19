#pragma once

#include <tape/core/io.h>
#include <tape/core/meta.h>
#include <tape/core/uuid.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tape_writer tape_writer;

// Zero disables a limit.
// A single message or index entry may exceed a limit.
typedef struct {
  size_t bytes;
  size_t count;
  uint64_t duration_ns; // publish timeline
} tape_block_limits;

typedef struct {
  tape_block_limits chunk;   // bytes must be positive
  tape_block_limits segment; // all zeros disable index segments
} tape_writer_options;

[[nodiscard]] tape_status tape_writer_open(
    tape_uuid uuid,
    tape_sink sink,
    tape_writer_options options,
    tape_writer **out);

// The writer copies names, encodings, schemas and payloads before returning.
// TAPE_ALREADY_EXISTS sets *id to the existing type id.
[[nodiscard]] tape_status tape_writer_add_type(
    tape_writer *writer,
    tape_string_view name,
    tape_string_view encoding,
    tape_bytes_view schema,
    tape_type_id *id);
[[nodiscard]] tape_status tape_writer_add_topic(
    tape_writer *writer,
    tape_string_view name,
    tape_type_id type_id,
    tape_compression compression,
    tape_topic_id *id);

[[nodiscard]] tape_status tape_writer_write(
    tape_writer *writer,
    tape_topic_id topic,
    tape_message message);
[[nodiscard]] tape_status tape_writer_flush(tape_writer *writer);

// Consumes the writer even on failure.
[[nodiscard]] tape_status tape_writer_close(tape_writer *writer);

#ifdef __cplusplus
}
#endif
