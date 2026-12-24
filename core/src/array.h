#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <tape/core/common.h>

// Resize an array to hold count items. Return nullptr on failure.
static inline void* realloc_array(void* const items, const size_t count, const size_t item_size) {
  if (count > SIZE_MAX / item_size) {
    return nullptr;
  }
  return realloc(items, count * item_size);
}

static inline bool same_bytes(const tape_bytes_view a, const tape_bytes_view b) {
  return a.size == b.size && (!a.size || !memcmp(a.data, b.data, a.size));
}

// Return a copy to free. Its data is nullptr on failure or if there are no bytes.
static inline tape_bytes_view copy_bytes(const tape_bytes_view bytes) {
  uint8_t* const data = bytes.size ? malloc(bytes.size) : nullptr;
  if (data) {
    memcpy(data, bytes.data, bytes.size);
  }
  return (tape_bytes_view){data, bytes.size};
}
