#pragma once

#include <tape/io.h>

static inline bool tape_uuid_supported(tape_uuid uuid) {
  return tape_uuid_is_v7(uuid) || tape_uuid_is_v4(uuid);
}

enum { TAPE_INDEX_ENTRY_SIZE = 60 };
