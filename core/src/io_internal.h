#pragma once

#include "core/src/common.h"

static inline uint16_t load_u16(const uint8_t *p) {
  return (uint16_t)(p[0] | p[1] << 8);
}

static inline uint32_t load_u32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}

static inline uint64_t load_u64(const uint8_t *p) {
  return load_u32(p) | (uint64_t)load_u32(p + 4) << 32;
}

static inline tape_status read_exact(tape_stream_read_fn read, void *context,
                                     uint8_t *dst, size_t size, bool *eof) {
  size_t offset = 0;
  while (offset < size) {
    size_t n = read(context, dst + offset, size - offset);
    if (n == SIZE_MAX || n > size - offset) {
      return TAPE_IO_ERROR;
    }
    if (!n) {
      if (!eof || offset) {
        return TAPE_TRUNCATED;
      }
      *eof = true;
      break;
    }
    offset += n;
  }
  return TAPE_OK;
}

static inline void store_u16(uint8_t *p, uint16_t value) {
  p[0] = (uint8_t)value;
  p[1] = (uint8_t)(value >> 8);
}

static inline void store_u32(uint8_t *p, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(value >> (8 * i));
  }
}

static inline void store_u64(uint8_t *p, uint64_t value) {
  store_u32(p, (uint32_t)value);
  store_u32(p + 4, (uint32_t)(value >> 32));
}

static inline bool send_all(tape_write_fn write, void *context,
                            const void *data, size_t size) {
  const uint8_t *p = data;
  while (size) {
    size_t n = write(context, p, size);
    if (!n || n == SIZE_MAX || n > size) {
      return false;
    }
    p += n;
    size -= n;
  }
  return true;
}
