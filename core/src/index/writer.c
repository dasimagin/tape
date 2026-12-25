#include "core/src/index/writer.h"

tape_status tape_index_writer_open(
    const tape_uuid uuid,
    const tape_output output,
    tape_index_writer* const out) {
  *out = (tape_index_writer){.output = output};
  return tape_write_header(INDEX_MAGIC, uuid, output);
}

tape_status tape_index_writer_append(
    const tape_index_writer* const writer,
    const tape_chunk_descriptor* const chunk) {
  return tape_loop_write(writer->output, chunk, sizeof(*chunk)) ? TAPE_OK : TAPE_IO_ERROR;
}

void tape_index_writer_close(tape_index_writer* const writer) { *writer = (tape_index_writer){}; }
