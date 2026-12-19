#pragma once

#include <tape/io.h>
#include <tape/metadata.h>
#include <tape/uuid.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tape_writer tape_writer;

typedef struct {
  size_t chunk_bytes;
  size_t chunk_messages;  // Zero disables the message count limit.
  size_t segment_entries; // Zero disables index segments.
} tape_writer_options;

// Supply one UUIDv7 per recording.
// Sinks remain caller-owned. Initialize fresh streams at offset zero.
[[nodiscard]] tape_status tape_writer_open(tape_uuid uuid, tape_sink meta,
                                           tape_sink index, tape_sink data,
                                           tape_writer_options options,
                                           tape_writer **out);
// Names, schemas and messages are copied before returning. Input ids are
// ignored.
[[nodiscard]] tape_status
tape_writer_add_topic(tape_writer *writer, tape_string_view name,
                      const tape_type_descriptor *type,
                      tape_compression compression, tape_topic_id *id);
[[nodiscard]] tape_status tape_writer_write(tape_writer *writer,
                                            tape_topic_id topic,
                                            tape_message message);
[[nodiscard]] tape_status tape_writer_flush(tape_writer *writer);
// Flush and consume the writer, including on failure.
[[nodiscard]] tape_status tape_writer_close(tape_writer *writer);

#ifdef __cplusplus
}
#endif
