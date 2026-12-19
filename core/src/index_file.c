#include "core/src/index_file.h"
#include "core/src/file_internal.h"

tape_status tape_index_read_file(FILE *file, tape_index_reader *reader) {
  return tape_index_read_stream(file ? read_bytes : nullptr, file, reader);
}

tape_status tape_index_read_entry_file(FILE *file, tape_chunk_descriptor *out) {
  if (!file || !out) {
    return TAPE_INVALID;
  }
  uint8_t record[TAPE_INDEX_ENTRY_SIZE];
  size_t n = read_bytes(file, record, sizeof record);
  if (n == SIZE_MAX) {
    return TAPE_IO_ERROR;
  }
  if (!n) {
    return TAPE_EOF;
  }
  return tape_index_decode_entry((tape_bytes_view){record, n}, out);
}

tape_status tape_index_write_file(const tape_index *index, FILE *file) {
  return tape_index_write_stream(index, file ? write_bytes : nullptr, file);
}

tape_status tape_index_append_entry_file(const tape_chunk_descriptor *entry,
                                         FILE *file) {
  return tape_index_append_entry(entry, file ? write_bytes : nullptr, file);
}

tape_status tape_index_append_stop_file(FILE *file) {
  return tape_index_append_stop(file ? write_bytes : nullptr, file);
}
