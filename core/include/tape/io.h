#pragma once

#include <tape/common.h>

#ifdef __cplusplus
extern "C" {
#endif

// Write up to size bytes. Short writes are allowed.
// Return SIZE_MAX on error. Zero also signals failure.
typedef size_t (*tape_write_fn)(void *context, const uint8_t *data,
                                size_t size);

// Return false on failure.
typedef bool (*tape_flush_fn)(void *context);

typedef struct {
  void *context;
  tape_write_fn write;
  tape_flush_fn flush; // optional
} tape_sink;

#ifdef __cplusplus
}
#endif
