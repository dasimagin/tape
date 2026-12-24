#pragma once

#include "core/src/common.h"
#include <tape/core/uuid.h>

#include <gtest/gtest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const tape_uuid uuid = {
    {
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
    },
};

struct Stream {
  uint8_t* data;
  size_t size;
  size_t pos = 0;
};

inline tape_ssize writeTwo(void* const context, const uint8_t* const data, size_t size) {
  Stream* const s = static_cast<Stream*>(context);
  if (size > 2) {
    size = 2;
  }
  if (size > s->size - s->pos) {
    return 0;
  }
  memcpy(s->data + s->pos, data, size);
  s->pos += size;
  return static_cast<tape_ssize>(size);
}
