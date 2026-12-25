#pragma once

#include "core/src/index/common.h"
#include <tape/core/io.h>

// Read the whole file and group its chunks by topic. Free the result even on failure.
[[nodiscard]] tape_status tape_index_read(
    const tape_input* const input,
    const size_t topic_count,
    tape_index* const out);
