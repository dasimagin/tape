#pragma once

#include <stdio.h>

#include "core/src/data.h"

#ifdef __cplusplus
extern "C" {
#endif

// Binary files, current position. The caller owns flush and close.
[[nodiscard]] tape_status tape_data_write_file(const tape_meta *meta,
                                               FILE *file,
                                               tape_data_writer *writer);
[[nodiscard]] tape_status tape_data_read_file(const tape_meta *meta, FILE *file,
                                              size_t max_body_size,
                                              tape_data_reader *reader);

#ifdef __cplusplus
}
#endif
