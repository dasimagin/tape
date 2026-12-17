#include "core/src/meta_file.h"
#include "core/src/file_internal.h"

tape_status tape_meta_read_file(FILE *file, const tape_meta **out) {
  return tape_meta_read_stream(file ? read_bytes : nullptr, file, out);
}

tape_status tape_meta_read_file_prefix(FILE *file, const tape_meta **out) {
  return tape_meta_read_stream_prefix(file ? read_bytes : nullptr, file, out);
}

tape_status tape_meta_write_file(const tape_meta *meta, FILE *file) {
  return tape_meta_write_stream(meta, file ? write_bytes : nullptr, file);
}

tape_status tape_meta_append_type_file(const tape_type_descriptor *type,
                                       FILE *file) {
  return tape_meta_append_type(type, file ? write_bytes : nullptr, file);
}

tape_status tape_meta_append_topic_file(const tape_topic_descriptor *topic,
                                        FILE *file) {
  return tape_meta_append_topic(topic, file ? write_bytes : nullptr, file);
}

tape_status tape_meta_append_segment_file(const tape_index_segment *segment,
                                          FILE *file) {
  return tape_meta_append_segment(segment, file ? write_bytes : nullptr, file);
}
