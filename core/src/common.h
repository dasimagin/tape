#pragma once

#include <tape/core/io.h>

// Read up to size bytes. Short reads are allowed.
// Return SIZE_MAX on error and zero at EOF.
typedef size_t (*tape_stream_read_fn)(void* const context, uint8_t* const data, const size_t size);

enum { TAPE_INDEX_ENTRY_SIZE = 60 };
