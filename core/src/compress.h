#pragma once

#include "core/src/buffer.h"
#include <tape/core/meta.h>

// Both functions put the result into the buffer and set *out to it.
// Without compression *out is the input and the buffer is not used.

[[nodiscard]] tape_status tape_compress(
    const tape_compression compression,
    const tape_bytes_view bytes,
    tape_buffer* const buffer,
    tape_bytes_view* const out);

// Return TAPE_CORRUPTED unless the result has exactly size bytes.
[[nodiscard]] tape_status tape_uncompress(
    const tape_compression compression,
    const tape_bytes_view bytes,
    const size_t size,
    tape_buffer* const buffer,
    tape_bytes_view* const out);
