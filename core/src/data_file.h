#pragma once

#include <stdio.h>

#include "core/src/data.h"

#ifdef __cplusplus
extern "C" {
#endif

// Binary files, current position. The caller owns flush and close.
[[nodiscard]] tape_status tape_data_write_file(
    const tape_meta* const meta,
    FILE* const file,
    tape_data_writer* const writer);
[[nodiscard]] tape_status tape_data_read_file(
    const tape_meta* const meta,
    FILE* const file,
    const size_t max_body_size,
    tape_data_reader* const reader);

#ifdef __cplusplus
}
#endif
