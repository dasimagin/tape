#pragma once

#include <tape/io.h>

// Read up to size bytes. Short reads are allowed.
// Return SIZE_MAX on error and zero at EOF.
typedef size_t (*tape_stream_read_fn)(void *context, uint8_t *data,
                                      size_t size);

enum { TAPE_INDEX_ENTRY_SIZE = 60 };
