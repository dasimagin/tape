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

// The writer copies the sink and options. Keep the output contexts alive until close.
// Pass nullptr for options to use 1 MiB per chunk and 256 entries per segment.
[[nodiscard]] tape_status tape_writer_open(
    const tape_uuid uuid,
    const tape_sink* const sink,
    const tape_writer_options* const options,
    tape_writer** const out);

// The writer copies names, encodings, schemas and payloads before returning.
// Both registration functions set *id to the existing ID on TAPE_ALREADY_EXISTS.
[[nodiscard]] tape_status tape_writer_add_type(
    tape_writer* const writer,
    const tape_string_view name,
    tape_string_view encoding,
    const tape_bytes_view schema,
    tape_type_id* const id);
[[nodiscard]] tape_status tape_writer_add_topic(
    tape_writer* const writer,
    const tape_string_view name,
    const tape_type_id type_id,
    const tape_compression compression,
    tape_topic_id* const id);

[[nodiscard]] tape_status tape_writer_write(
    tape_writer* const writer,
    const tape_topic_id topic,
    tape_message message);
[[nodiscard]] tape_status tape_writer_flush(tape_writer* const writer);

// Consumes the writer even on failure.
[[nodiscard]] tape_status tape_writer_close(tape_writer* const writer);

#ifdef __cplusplus
}
#endif
