#pragma once

#include <tape/common.h>

#ifdef __cplusplus
extern "C" {
#endif

// Transfer up to size bytes. Short transfers are allowed. Return SIZE_MAX
// on error. Zero means EOF on read and failure on write.
typedef size_t (*tape_read_fn)(void *context, uint8_t *data, size_t size);
typedef size_t (*tape_write_fn)(void *context, const uint8_t *data,
                                size_t size);

typedef struct {
  tape_write_fn write;
  void *context;
  // Optional. Return false on failure.
  bool (*flush)(void *context);
} tape_sink;

#ifdef __cplusplus
}
#endif
