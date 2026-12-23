#pragma once

#include <tape/core/common.h>

#ifdef __cplusplus
extern "C" {
#endif

// Read up to size bytes at an absolute byte offset. Short reads are allowed.
// Return a negative value on error and zero at EOF.
typedef tape_ssize (*tape_read_fn)(
    void* const context,
    const uint64_t offset,
    uint8_t* const data,
    const size_t size);

typedef struct {
  void* context;
  tape_read_fn read;
  uint64_t size; // stream size in bytes
} tape_input;

typedef struct {
  tape_input meta;
  tape_input index;
  tape_input data;
} tape_source;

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
