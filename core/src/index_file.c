#include "core/src/index_file.h"
#include "core/src/file_internal.h"

tape_status tape_index_read_file(FILE* const file, tape_index_reader* const reader) {
  return tape_index_read_stream(file ? read_bytes : nullptr, file, reader);
}

tape_status tape_index_read_entry_file(FILE* const file, tape_chunk_descriptor* const out) {
  if (!file || !out) {
    return TAPE_INVALID;
  }
  uint8_t record[TAPE_INDEX_ENTRY_SIZE];
  const size_t n = read_bytes(file, record, sizeof record);
  if (n == SIZE_MAX) {
    return TAPE_IO_ERROR;
  }
  if (!n) {
    return TAPE_EOF;
  }
  return tape_index_decode_entry((tape_bytes_view){record, n}, out);
}

tape_status tape_index_write_file(const tape_index* const index, FILE* const file) {
  return tape_index_write_stream(index, file ? write_bytes : nullptr, file);
}

tape_status tape_index_append_entry_file(
    const tape_chunk_descriptor* const entry,
    FILE* const file) {
  return tape_index_append_entry(entry, file ? write_bytes : nullptr, file);
}

tape_status tape_index_append_stop_file(FILE* const file) {
  return tape_index_append_stop(file ? write_bytes : nullptr, file);
}
