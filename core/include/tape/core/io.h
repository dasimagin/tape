#pragma once

#include <tape/core/common.h>

#ifdef __cplusplus
extern "C" {
#endif

// Write up to size bytes. Short writes are allowed.
// Return a negative value on error. Zero also signals failure.
typedef tape_ssize (
    *tape_write_fn)(void* const context, const uint8_t* const data, const size_t size);

typedef struct {
  void* context;
  tape_write_fn write;
} tape_output;

typedef struct {
  tape_output meta;
  tape_output index;
  tape_output data;
} tape_sink;

#ifdef __cplusplus
}
#endif
