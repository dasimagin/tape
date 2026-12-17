#include "core/src/data_file.h"
#include "core/src/file_internal.h"

tape_status tape_data_write_file(const tape_meta *meta, FILE *file,
                                 tape_data_writer *writer) {
  return tape_data_write_stream(meta, file ? write_bytes : nullptr, file,
                                writer);
}

tape_status tape_data_read_file(const tape_meta *meta, FILE *file,
                                size_t max_body_size,
                                tape_data_reader *reader) {
  return tape_data_read_stream(meta, file ? read_bytes : nullptr, file,
                               max_body_size, reader);
}
