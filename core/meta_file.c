#include "core/meta_file.h"

static size_t read_bytes(void *context, uint8_t *data, size_t size) {
    FILE *file = context;
    size_t n = fread(data, 1, size, file);
    return ferror(file) ? SIZE_MAX : n;
}

static size_t write_bytes(void *context, const uint8_t *data, size_t size) {
    FILE *file = context;
    size_t n = fwrite(data, 1, size, file);
    return ferror(file) ? SIZE_MAX : n;
}

tape_status tape_meta_read_file(FILE *file, const tape_meta **out) {
    return tape_meta_read_stream(file ? read_bytes : nullptr, file, out);
}

tape_status tape_meta_read_file_prefix(FILE *file, const tape_meta **out) {
    return tape_meta_read_stream_prefix(file ? read_bytes : nullptr, file, out);
}

tape_status tape_meta_write_file(const tape_meta *meta, FILE *file) {
    return tape_meta_write_stream(meta, file ? write_bytes : nullptr, file);
}

tape_status tape_meta_append_segment_file(const tape_index_segment *segment, FILE *file) {
    return tape_meta_append_segment(segment, file ? write_bytes : nullptr, file);
}
