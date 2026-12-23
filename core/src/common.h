#pragma once

#include <tape/core/io.h>
#include <tape/core/uuid.h>

// Read up to size bytes. Short reads are allowed.
// Return SIZE_MAX on error and zero at EOF.
typedef size_t (*tape_stream_read_fn)(void* const context, uint8_t* const data, const size_t size);

enum { TAPE_INDEX_ENTRY_SIZE = 60 };

// Check the version and variant bits for UUIDv7.
static inline bool tape_uuid_is_valid(const tape_uuid uuid) {
  return (uuid.bytes[6] & 0xf0) == 0x70 && (uuid.bytes[8] & 0xc0) == 0x80;
}
