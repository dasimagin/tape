#include "core/src/data/writer.h"
#include "core/src/array.h"
#include "core/src/compress.h"

#include <stdlib.h>
#include <string.h>

tape_status tape_chunk_buffer_add(
    tape_chunk_buffer* const buffer,
    const tape_message* const message) {
  const tape_bytes_view payload = message->payload;
  const data_message_header header = {
      .publish_ts = message->publish_ts,
      .source_ts = message->source_ts,
      .size = payload.size,
  };

  tape_buffer* const messages = &buffer->messages;
  const size_t size = messages->size + sizeof(header) + payload.size;
  if (!tape_buffer_reserve(messages, size > MIN_CHUNK_CAPACITY ? size : MIN_CHUNK_CAPACITY)) {
    return TAPE_NO_MEMORY;
  }
  memcpy(messages->data + messages->size, &header, sizeof(header));
  if (payload.size) {
    memcpy(messages->data + messages->size + sizeof(header), payload.data, payload.size);
  }
  messages->size = size;

  if (!buffer->message_count) {
    buffer->publish = (tape_time_range){message->publish_ts, message->publish_ts};
    buffer->source = (tape_time_range){message->source_ts, message->source_ts};
  }
  extend_range(&buffer->publish, message->publish_ts);
  extend_range(&buffer->source, message->source_ts);
  ++buffer->message_count;
  return TAPE_OK;
}

void tape_chunk_buffer_clear(tape_chunk_buffer* const buffer) {
  buffer->messages.size = 0;
  buffer->message_count = 0;
}

void tape_chunk_buffer_free(tape_chunk_buffer* const buffer) {
  tape_buffer_free(&buffer->messages);
  *buffer = (tape_chunk_buffer){};
}

tape_status tape_data_writer_open(
    const tape_uuid uuid,
    const tape_output output,
    tape_data_writer* const out) {
  *out = (tape_data_writer){.output = output, .offset = sizeof(file_header)};
  return tape_write_header(DATA_MAGIC, uuid, output);
}

tape_status tape_data_writer_add_topic(tape_data_writer* const writer) {
  tape_chunk_buffer* const chunks =
      realloc_array(writer->chunks, writer->chunk_count + 1, sizeof(tape_chunk_buffer));
  if (!chunks) {
    return TAPE_NO_MEMORY;
  }
  writer->chunks = chunks;
  chunks[writer->chunk_count++] = (tape_chunk_buffer){};
  return TAPE_OK;
}

tape_status tape_data_writer_add_message(
    tape_data_writer* const writer,
    const tape_message* const message) {
  return tape_chunk_buffer_add(&writer->chunks[message->topic_id], message);
}

tape_status tape_data_writer_flush(
    tape_data_writer* const writer,
    const tape_topic_descriptor* const topic,
    tape_chunk_descriptor* const out) {
  tape_chunk_buffer* const chunk = &writer->chunks[topic->id];
  const tape_bytes_view messages = {chunk->messages.data, chunk->messages.size};
  tape_bytes_view body;
  const tape_status status =
      tape_compress(topic->compression, messages, &writer->compressed, &body);
  if (status != TAPE_OK) {
    return status;
  }

  const data_chunk_header header = {
      .topic_id = topic->id,
      .compressed_size = body.size,
      .uncompressed_size = messages.size,
  };
  const bool written = tape_loop_write(writer->output, &header, sizeof(header))
      && tape_loop_write(writer->output, body.data, body.size);
  if (!written) {
    return TAPE_IO_ERROR;
  }

  *out = (tape_chunk_descriptor){
      .topic_id = topic->id,
      .offset = writer->offset,
      .length = sizeof(header) + body.size,
      .publish = chunk->publish,
      .source = chunk->source,
      .message_count = chunk->message_count,
  };
  writer->offset += out->length;
  tape_chunk_buffer_clear(chunk);
  return TAPE_OK;
}

void tape_data_writer_close(tape_data_writer* const writer) {
  for (size_t i = 0; i < writer->chunk_count; ++i) {
    tape_chunk_buffer_free(&writer->chunks[i]);
  }
  free(writer->chunks);
  tape_buffer_free(&writer->compressed);
  *writer = (tape_data_writer){};
}
