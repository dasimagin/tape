#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <tape/core/common.h>

// Resize an array to hold one more item. Return nullptr on failure.
static inline void* add_slot(void* const items, const size_t count, const size_t item_size) {
  if (count >= SIZE_MAX / item_size) {
    return nullptr;
  }
  return realloc(items, (count + 1) * item_size);
}

static inline bool same_bytes(const tape_bytes_view a, const tape_bytes_view b) {
  return a.size == b.size && (!a.size || !memcmp(a.data, b.data, a.size));
}
