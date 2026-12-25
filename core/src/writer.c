#include "core/src/data/writer.h"
#include "core/src/index/writer.h"
#include "core/src/meta/writer.h"
#include <tape/core.h>

#include <stdlib.h>

struct tape_writer {
  tape_meta_writer meta_writer;
  tape_index_writer index_writer;
  tape_data_writer data_writer;
  tape_writer_options options;
  tape_topic_id topic; // topic of the last message
  tape_status status;  // set on the first failed write
};

tape_status tape_writer_open(
    const tape_uuid uuid,
    const tape_sink* const sink,
    const tape_writer_options* const options,
    tape_writer** const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  *out = nullptr;
  if (!tape_uuid_is_valid(uuid)
      || !sink
      || !sink->meta.write
      || !sink->index.write
      || !sink->data.write
      || (options && !options->chunk_bytes)) {
    return TAPE_INVALID;
  }
  tape_writer* const writer = calloc(1, sizeof(*writer));
  if (!writer) {
    return TAPE_NO_MEMORY;
  }
  writer->options = options ? *options : (tape_writer_options){.chunk_bytes = 1 << 20};
  tape_status status = tape_meta_writer_open(uuid, sink->meta, &writer->meta_writer);
  if (status == TAPE_OK) {
    status = tape_data_writer_open(uuid, sink->data, &writer->data_writer);
  }
  if (status == TAPE_OK) {
    status = tape_index_writer_open(uuid, sink->index, &writer->index_writer);
  }
  if (status != TAPE_OK) {
    (void)tape_writer_close(writer);
    return status;
  }
  *out = writer;
  return TAPE_OK;
}

tape_status tape_writer_add_type(
    tape_writer* const writer,
    const tape_string_view name,
    const tape_string_view encoding,
    const tape_bytes_view schema,
    tape_type_id* const id) {
  if (!writer || !id) {
    return TAPE_INVALID;
  }
  if (writer->status != TAPE_OK) {
    return writer->status;
  }
  const tape_string_view raw = {"raw", 3};
  const tape_status status = tape_meta_writer_add_type(
      &writer->meta_writer,
      name,
      encoding.size ? encoding : raw,
      schema,
      id);
  if (status == TAPE_IO_ERROR) {
    writer->status = status;
  }
  return status;
}

tape_status tape_writer_add_topic(
    tape_writer* const writer,
    const tape_string_view name,
    const tape_type_id type_id,
    const tape_compression compression,
    tape_topic_id* const id) {
  if (!writer || !id) {
    return TAPE_INVALID;
  }
  if (writer->status != TAPE_OK) {
    return writer->status;
  }
  const tape_status status =
      tape_meta_writer_add_topic(&writer->meta_writer, name, type_id, compression, id);
  if (status == TAPE_OK) {
    // The topic is already in meta, so the writer cannot continue without its chunk.
    writer->status = tape_data_writer_add_topic(&writer->data_writer);
    return writer->status;
  }
  if (status == TAPE_IO_ERROR) {
    writer->status = status;
  }
  return status;
}

// Write the chunk of the topic and its index entry. Do nothing if it has no messages.
static tape_status flush(tape_writer* const writer, const tape_topic_id topic_id) {
  if (!writer->data_writer.chunks[topic_id].message_count) {
    return TAPE_OK;
  }
  tape_chunk_descriptor chunk;
  writer->status = tape_data_writer_flush(
      &writer->data_writer,
      &writer->meta_writer.meta.topics[topic_id],
      &chunk);
  if (writer->status == TAPE_OK) {
    writer->status = tape_index_writer_append(&writer->index_writer, &chunk);
  }
  return writer->status;
}

// Check that the chunk stays within the limits with one more message.
static bool fits(
    const tape_writer_options* const options,
    const tape_chunk_buffer* const chunk,
    const tape_message* const message) {
  const size_t size = sizeof(data_message_header) + message->payload.size;
  tape_time_range publish = chunk->publish;
  extend_range(&publish, message->publish_ts);
  return chunk->messages.size + size <= options->chunk_bytes
      && (!options->chunk_duration_ns || publish.max - publish.min <= options->chunk_duration_ns);
}

// Check that the chunk has reached one of the limits.
static bool full(const tape_writer_options* const options, const tape_chunk_buffer* const chunk) {
  const uint64_t duration = chunk->publish.max - chunk->publish.min;
  return chunk->messages.size >= options->chunk_bytes
      || chunk->message_count == options->chunk_messages
      || (options->chunk_duration_ns && duration >= options->chunk_duration_ns);
}

tape_status tape_writer_write(tape_writer* const writer, const tape_message* const message) {
  if (!writer
      || !message
      || message->topic_id >= writer->meta_writer.meta.topic_count
      || (message->payload.size && !message->payload.data)) {
    return TAPE_INVALID;
  }
  if (writer->status != TAPE_OK) {
    return writer->status;
  }

  const tape_topic_id topic = message->topic_id;
  const tape_chunk_buffer* const chunk = &writer->data_writer.chunks[topic];
  if (message->publish_ts < chunk->publish.max || message->source_ts < chunk->source.max) {
    return TAPE_INVALID;
  }

  if (topic != writer->topic && flush(writer, writer->topic) != TAPE_OK) {
    return writer->status;
  }
  writer->topic = topic;

  if (!fits(&writer->options, chunk, message) && flush(writer, topic) != TAPE_OK) {
    return writer->status;
  }
  const tape_status status = tape_data_writer_add_message(&writer->data_writer, message);
  if (status != TAPE_OK) {
    return status;
  }
  return full(&writer->options, chunk) ? flush(writer, topic) : TAPE_OK;
}

tape_status tape_writer_close(tape_writer* const writer) {
  if (!writer) {
    return TAPE_INVALID;
  }
  tape_status status = writer->status;
  for (size_t i = 0; i < writer->data_writer.chunk_count && status == TAPE_OK; ++i) {
    status = flush(writer, (tape_topic_id)i);
  }
  tape_data_writer_close(&writer->data_writer);
  tape_index_writer_close(&writer->index_writer);
  tape_meta_writer_close(&writer->meta_writer);
  free(writer);
  return status;
}
