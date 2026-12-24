#pragma once

#include <string.h>
#include <tape/core/common.h>

static inline bool valid_string(const tape_string_view string) {
  return string.data && string.size;
}

static inline bool same_string(const tape_string_view a, const tape_string_view b) {
  return a.size == b.size && !memcmp(a.data, b.data, a.size);
}
