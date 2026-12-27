#pragma once

#include "core/src/little_endian_guard.h"
#include <tape/core/io.h>

// Repeat short writes until all bytes are written. Return false on failure.
[[nodiscard]] bool tape_loop_write(
    const tape_output output,
    const void* const data,
    const size_t size);
