#pragma once

#include <stdio.h>

#include "core/meta.h"

#ifdef __cplusplus
extern "C" {
#endif

// Use binary mode. The caller owns the file, including flush and close.
[[nodiscard]] tape_status tape_meta_read_file(FILE *file, const tape_meta **out);
[[nodiscard]] tape_status tape_meta_read_file_prefix(FILE *file, const tape_meta **out);
[[nodiscard]] tape_status tape_meta_write_file(const tape_meta *meta, FILE *file);
[[nodiscard]] tape_status tape_meta_append_segment_file(const tape_index_segment *segment,
                                                       FILE *file);

#ifdef __cplusplus
}
#endif
