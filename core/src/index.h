#pragma once

#include "core/src/common.h"
#include <tape/uuid.h>

// One chunk in data. Offsets are absolute and time bounds are inclusive.
typedef struct {
  tape_topic_id topic_id;
  uint64_t offset;
  uint64_t length;
  tape_time_range publish;
  tape_time_range source;
  uint64_t message_count;
} tape_chunk_descriptor;

// Borrowed input for a batch write. A zero count writes only the UUID.
typedef struct {
  tape_uuid uuid;
  const tape_chunk_descriptor *entries;
  size_t entry_count;
} tape_index;

// Caller-owned cursor. Only uuid is intended for inspection.
typedef struct {
  tape_uuid uuid;
  tape_stream_read_fn read;
  void *context;
  tape_bytes_view remaining;
  uint64_t data_end;
  tape_status status;
} tape_index_reader;

#ifdef __cplusplus
extern "C" {
#endif

// Decode or encode one entry without a file header. Only the first 60 bytes
// are accessed. The caller checks cross-entry order for random access.
[[nodiscard]] tape_status tape_index_decode_entry(tape_bytes_view bytes,
                                                  tape_chunk_descriptor *out);
[[nodiscard]] tape_status
tape_index_encode_entry(const tape_chunk_descriptor *entry, uint8_t *data,
                        size_t capacity);
// Inclusive overlap selects candidate chunks. Individual timestamps may differ.
[[nodiscard]] bool tape_index_matches(const tape_chunk_descriptor *entry,
                                      tape_topic_id topic,
                                      tape_timeline timeline,
                                      tape_time_range time);

// Read the header only. Keep the buffer or stream alive during iteration.
[[nodiscard]] tape_status tape_index_read_buffer(tape_bytes_view buffer,
                                                 tape_index_reader *reader);
[[nodiscard]] tape_status tape_index_read_stream(tape_stream_read_fn read,
                                                 void *context,
                                                 tape_index_reader *reader);
// TAPE_STOP signals a clean close. TAPE_EOF means no more available bytes.
// Both statuses and errors are terminal.
// The prefix variant tolerates a short tail at EOF.
[[nodiscard]] tape_status tape_index_next(tape_index_reader *reader,
                                          tape_chunk_descriptor *out);
[[nodiscard]] tape_status tape_index_next_prefix(tape_index_reader *reader,
                                                 tape_chunk_descriptor *out);

[[nodiscard]] tape_status tape_index_encoded_size(const tape_index *index,
                                                  size_t *size);
// The output buffer must not overlap the input. A short buffer stays unchanged.
[[nodiscard]] tape_status tape_index_write_buffer(const tape_index *index,
                                                  uint8_t *data,
                                                  size_t capacity,
                                                  size_t *written);
[[nodiscard]] tape_status tape_index_write_stream(const tape_index *index,
                                                  tape_write_fn write,
                                                  void *context);
// Append exactly once after the last chunk. No further entries may follow.
[[nodiscard]] tape_status tape_index_encode_stop(uint8_t *data,
                                                 size_t capacity);
[[nodiscard]] tape_status tape_index_append_stop(tape_write_fn write,
                                                 void *context);
// Append at EOF. The caller ensures ordering and persists the chunk first.
[[nodiscard]] tape_status
tape_index_append_entry(const tape_chunk_descriptor *entry, tape_write_fn write,
                        void *context);

#ifdef __cplusplus
}
#endif
