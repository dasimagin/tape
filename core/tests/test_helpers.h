#pragma once

#include "core/src/common.h"
#include <tape/core/uuid.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const tape_uuid uuid = {{
    0x01,
    0x23,
    0x45,
    0x67,
    0x89,
    0xab,
    0x7c,
    0xde,
    0x8f,
    0x10,
    0x32,
    0x54,
    0x76,
    0x98,
    0xba,
    0xdc,
}};

// Keep checks active in optimized builds.
#define CHECK(expr)                                                                                \
  do {                                                                                             \
    if (!(expr)) {                                                                                 \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr);                                   \
      exit(EXIT_FAILURE);                                                                          \
    }                                                                                              \
  } while (0)

typedef struct {
  uint8_t *data;
  size_t size;
  size_t pos;
} stream;

static size_t read_one(void *context, uint8_t *data, size_t size) {
  stream *s = context;
  CHECK(size > 0);
  if (s->pos == s->size) {
    return 0;
  }
  *data = s->data[s->pos++];
  return 1;
}

static size_t write_two(void *context, const uint8_t *data, size_t size) {
  stream *s = context;
  if (size > 2) {
    size = 2;
  }
  if (size > s->size - s->pos) {
    return 0;
  }
  memcpy(s->data + s->pos, data, size);
  s->pos += size;
  return size;
}

static size_t fail_read(void *, uint8_t *, size_t) { return SIZE_MAX; }
