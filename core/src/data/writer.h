#pragma once

#include "core/src/buffer.h"
#include "core/src/data/common.h"
#include "core/src/index/common.h"
#include <tape/core/io.h>
#include <tape/core/meta.h>

// Messages of one chunk in the file format.
typedef struct {
  tape_buffer messages;
  uint64_t message_count;
  tape_time_range publish;
  tape_time_range source;
} tape_chunk_buffer;

[[nodiscard]] tape_status tape_chunk_buffer_add(
    tape_chunk_buffer* const buffer,
    const tape_message* const message);

// Remove all messages, but keep the memory for the next chunk.
// The time ranges stay to check the order of the next message.
void tape_chunk_buffer_clear(tape_chunk_buffer* const buffer);

void tape_chunk_buffer_free(tape_chunk_buffer* const buffer);

typedef struct {
  tape_output output;
  uint64_t offset;
  tape_chunk_buffer* chunks; // one per topic, indexed by topic ID
  size_t chunk_count;
  tape_buffer compressed; // reused by all chunks
} tape_data_writer;

// Write initial header, close even on failure.
[[nodiscard]] tape_status tape_data_writer_open(
    const tape_uuid uuid,
    const tape_output output,
    tape_data_writer* const out);

// Add an empty chunk for the next topic ID.
[[nodiscard]] tape_status tape_data_writer_add_topic(tape_data_writer* const writer);

// Copy the message into the chunk of its topic.
[[nodiscard]] tape_status tape_data_writer_add_message(
    tape_data_writer* const writer,
    const tape_message* const message);

// Compress and write the chunk of the topic. Set *out to its index entry.
// The chunk must have messages. It is empty afterwards.
[[nodiscard]] tape_status tape_data_writer_flush(
    tape_data_writer* const writer,
    const tape_topic_descriptor* const topic,
    tape_chunk_descriptor* const out);

void tape_data_writer_close(tape_data_writer* const writer);
