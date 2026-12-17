#pragma once

#include <stdio.h>

#include "core/src/common.h"

static inline size_t read_bytes(void *context, uint8_t *data, size_t size) {
  FILE *file = context;
  size_t n = fread(data, 1, size, file);
  return ferror(file) ? SIZE_MAX : n;
}

static inline size_t write_bytes(void *context, const uint8_t *data,
                                 size_t size) {
  FILE *file = context;
  size_t n = fwrite(data, 1, size, file);
  return ferror(file) ? SIZE_MAX : n;
}
