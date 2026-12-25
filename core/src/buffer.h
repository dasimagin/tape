#pragma once

#include <stdint.h>
#include <stdlib.h>

// Growable bytes.
typedef struct {
  uint8_t* data;
  size_t size;     // bytes used
  size_t capacity; // bytes allocated
} tape_buffer;

// Make room for size bytes in total. Return false if out of memory.
[[nodiscard]] static inline bool tape_buffer_reserve(tape_buffer* const buffer, const size_t size) {
  if (size <= buffer->capacity) {
    return true;
  }
  const size_t doubled = 2 * buffer->capacity;
  const size_t capacity = size > doubled ? size : doubled;
  uint8_t* const data = realloc(buffer->data, capacity);
  if (!data) {
    return false;
  }
  buffer->data = data;
  buffer->capacity = capacity;
  return true;
}

static inline void tape_buffer_free(tape_buffer* const buffer) {
  free(buffer->data);
  *buffer = (tape_buffer){};
}
