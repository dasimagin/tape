#pragma once

#include <tape/core/common.h>

// Shared file header containing a UUIDv7 in RFC 9562 byte order.
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

#ifdef __cplusplus
extern "C" {
#endif

// Generate a UUIDv7.
[[nodiscard]] tape_status tape_uuid_generate(tape_uuid* const out);

// Check the version and variant bits for UUIDv7.
bool tape_uuid_is_valid(const tape_uuid uuid);

// Extract the UUIDv7 timestamp in milliseconds since the Unix epoch.
[[nodiscard]] tape_status tape_uuid_timestamp_ms(const tape_uuid uuid, uint64_t* const out);

#ifdef __cplusplus
}
#endif
