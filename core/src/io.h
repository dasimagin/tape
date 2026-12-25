#pragma once

#include "core/src/little_endian_guard.h"
#include <tape/core/io.h>

static inline bool loop_write(const tape_output output, const void* const data, size_t size) {
  const uint8_t* p = data;
  while (size) {
    const tape_ssize n = output.write(output.context, p, size);
    if (n <= 0 || (uint64_t)n > size) {
      return false;
    }
    p += n;
    size -= (size_t)n;
  }
  return true;
}

static inline tape_status read_at(
    const tape_input* const input,
    uint64_t offset,
    uint8_t* data,
    size_t size) {
  if (offset > input->size || size > input->size - offset) {
    return TAPE_CORRUPTED;
  }
  while (size) {
    const tape_ssize n = input->read(input->context, offset, data, size);
    if (n < 0 || (uint64_t)n > size) {
      return TAPE_IO_ERROR;
    }
    if (!n) {
      return TAPE_CORRUPTED;
    }
    data += n;
    offset += (uint64_t)n;
    size -= (size_t)n;
  }
  return TAPE_OK;
}
