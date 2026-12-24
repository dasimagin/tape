#pragma once

#include "core/src/meta/common.h"
#include <tape/core/io.h>

// Read the whole file. Free the result even on failure.
[[nodiscard]] tape_status tape_meta_read(const tape_input* const input, tape_meta* const out);
