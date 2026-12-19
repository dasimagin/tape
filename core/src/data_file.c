#include "core/src/data_file.h"
#include "core/src/file_internal.h"

tape_status tape_data_write_file(
    const tape_meta* const meta,
    FILE* const file,
    tape_data_writer* const writer) {
  return tape_data_write_stream(meta, file ? write_bytes : nullptr, file, writer);
}

tape_status tape_data_read_file(
    const tape_meta* const meta,
    FILE* const file,
    const size_t max_body_size,
    tape_data_reader* const reader) {
  return tape_data_read_stream(meta, file ? read_bytes : nullptr, file, max_body_size, reader);
}
