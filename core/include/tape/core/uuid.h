#pragma once

#include <tape/core/common.h>

// UUIDv7 in RFC 9562 byte order.
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

#ifdef __cplusplus
extern "C" {
#endif

// Generate a UUIDv7.
[[nodiscard]] tape_status tape_uuid_generate(tape_uuid* const out);

// Extract the UUIDv7 timestamp in milliseconds since the Unix epoch.
[[nodiscard]] tape_status tape_uuid_timestamp_ms(const tape_uuid uuid, uint64_t* const out);

#ifdef __cplusplus
}
#endif
