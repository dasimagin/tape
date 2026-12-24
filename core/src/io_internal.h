#pragma once

#include "core/src/common.h"
#include "core/src/little_endian_guard.h"

static inline uint16_t load_u16(const uint8_t* const p) { return (uint16_t)(p[0] | p[1] << 8); }

static inline uint32_t load_u32(const uint8_t* const p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline uint64_t load_u64(const uint8_t* const p) {
  return load_u32(p) | (uint64_t)load_u32(p + 4) << 32;
}

static inline void store_u16(uint8_t* const p, const uint16_t value) {
  p[0] = (uint8_t)value;
  p[1] = (uint8_t)(value >> 8);
}

static inline void store_u32(uint8_t* const p, const uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(value >> (8 * i));
  }
}

static inline void store_u64(uint8_t* const p, const uint64_t value) {
  store_u32(p, (uint32_t)value);
  store_u32(p + 4, (uint32_t)(value >> 32));
}

static inline bool send_all(
    const tape_write_fn write,
    void* const context,
    const void* const data,
    size_t size) {
  const uint8_t* p = data;
  while (size) {
    const tape_ssize n = write(context, p, size);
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
