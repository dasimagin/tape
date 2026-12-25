#pragma once

#include "core/src/little_endian_guard.h"
#include <tape/core/io.h>

// Repeat short writes until all bytes are written. Return false on failure.
[[nodiscard]] bool tape_loop_write(
    const tape_output output,
    const void* const data,
    const size_t size);

// Repeat short reads until all bytes are read. Return TAPE_CORRUPTED if the input is too short.
[[nodiscard]] tape_status tape_read_at(
    const tape_input* const input,
    const uint64_t offset,
    uint8_t* const data,
    const size_t size);
