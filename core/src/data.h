#pragma once

#include "core/src/index.h"
#include "core/src/meta.h"

enum { TAPE_CHUNK_HEADER_SIZE = 28, TAPE_MESSAGE_HEADER_SIZE = 24 };

// A validated view. Message payloads borrow the decoded body.
typedef struct {
  tape_chunk_descriptor descriptor;
  tape_bytes_view body;
} tape_chunk;

typedef struct {
  uint8_t *data;
  size_t capacity;
} tape_workspace;

// Caller-owned cursors. Keep meta (including its topic array) alive and
// unchanged until close. Do not copy open cursors.
typedef struct {
  const tape_meta *meta;
  tape_write_fn write;
  void *context;
  uint8_t *buffer;
  size_t capacity;
  uint64_t offset;
  tape_workspace raw;
  tape_workspace stored;
  tape_status status;
} tape_data_writer;

typedef struct {
  const tape_meta *meta;
  tape_stream_read_fn read;
  void *context;
  tape_bytes_view buffer;
  size_t max_body_size;
  uint64_t offset;
  tape_workspace raw;
  tape_workspace stored;
  tape_status status;
} tape_data_reader;

#ifdef __cplusplus
extern "C" {
#endif

// Start a file by writing the UUID. Input payloads must not overlap output.
[[nodiscard]] tape_status tape_data_write_buffer(const tape_meta *meta,
                                                 uint8_t *data, size_t capacity,
                                                 tape_data_writer *writer);
[[nodiscard]] tape_status tape_data_write_stream(const tape_meta *meta,
                                                 tape_write_fn write,
                                                 void *context,
                                                 tape_data_writer *writer);
// On success, entry describes the bytes written. Persist data before
// committing entry to the index. A stream I/O error is terminal.
[[nodiscard]] tape_status tape_data_append_chunk(tape_data_writer *writer,
                                                 tape_topic_id topic,
                                                 const tape_message *messages,
                                                 size_t count,
                                                 tape_chunk_descriptor *entry);
void tape_data_writer_close(tape_data_writer *writer);

// Verify the UUID against meta. max_body_size limits both stored and decoded
// bytes per chunk. The input buffer must remain alive and unchanged.
[[nodiscard]] tape_status tape_data_read_buffer(const tape_meta *meta,
                                                tape_bytes_view buffer,
                                                size_t max_body_size,
                                                tape_data_reader *reader);
[[nodiscard]] tape_status tape_data_read_stream(const tape_meta *meta,
                                                tape_stream_read_fn read,
                                                void *context,
                                                size_t max_body_size,
                                                tape_data_reader *reader);
// Physical iteration includes complete chunks even if not committed. Use
// read_indexed for committed reads. Views expire on the next read or close.
[[nodiscard]] tape_status tape_data_next(tape_data_reader *reader,
                                         tape_chunk *out);
// Buffers use the absolute entry offset. Position a stream at the chunk
// before this call. Subsequent iteration continues after the selected chunk.
[[nodiscard]] tape_status
tape_data_read_indexed(tape_data_reader *reader,
                       const tape_chunk_descriptor *entry, tape_chunk *out);
// Decode just the requested range. Keep bytes alive while using the returned
// view.
[[nodiscard]] tape_status
tape_data_read_range(tape_data_reader *reader,
                     const tape_chunk_descriptor *entry, tape_bytes_view bytes,
                     tape_chunk *out);
void tape_data_reader_close(tape_data_reader *reader);

// Start with a copy of chunk.body. The cursor advances on success only.
[[nodiscard]] tape_status tape_message_next(tape_bytes_view *cursor,
                                            tape_message *out);

#ifdef __cplusplus
}
#endif
