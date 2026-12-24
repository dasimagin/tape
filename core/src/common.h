#pragma once

#include <tape/core/io.h>
#include <tape/core/uuid.h>

enum { TAPE_INDEX_ENTRY_SIZE = 60 };

// Check the version and variant bits for UUIDv7.
static inline bool tape_uuid_is_valid(const tape_uuid uuid) {
  return (uuid.bytes[6] & 0xf0) == 0x70 && (uuid.bytes[8] & 0xc0) == 0x80;
}
