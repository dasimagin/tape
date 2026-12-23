#pragma once

#include <stdio.h>

#include "core/src/common.h"

static inline size_t read_bytes(void* const context, uint8_t* const data, const size_t size) {
  FILE* const file = context;
  const size_t n = fread(data, 1, size, file);
  return ferror(file) ? SIZE_MAX : n;
}

static inline tape_ssize write_bytes(
    void* const context,
    const uint8_t* const data,
    const size_t size) {
  FILE* const file = context;
  const size_t n = fwrite(data, 1, size, file);
  return ferror(file) ? -1 : (tape_ssize)n;
}
