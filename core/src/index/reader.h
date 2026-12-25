#pragma once

#include "core/src/index/common.h"
#include <tape/core/io.h>

// Read the whole file. Free the result even on failure.
[[nodiscard]] tape_status tape_index_read(const tape_input* const input, tape_index* const out);
