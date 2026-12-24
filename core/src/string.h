#pragma once

#include <stdlib.h>
#include <string.h>
#include <tape/core/common.h>

static inline bool valid_string(const tape_string_view string) {
  return string.data && string.size;
}

static inline bool same_string(const tape_string_view a, const tape_string_view b) {
  return a.size == b.size && !memcmp(a.data, b.data, a.size);
}

// Return a copy to free. Its data is nullptr on failure or if the string is empty.
static inline tape_string_view copy_string(const tape_string_view string) {
  char* const data = string.size ? malloc(string.size) : nullptr;
  if (data) {
    memcpy(data, string.data, string.size);
  }
  return (tape_string_view){data, string.size};
}
