#pragma once

#include <tape/common.h>

// Shared file header, in RFC 9562 byte order.
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

#ifdef __cplusplus
extern "C" {
#endif

// Generate a UUIDv7 using the system clock and 74 random bits.
[[nodiscard]] tape_status tape_uuid_generate(tape_uuid *out);
// Check the UUIDv7 version and variant bits.
bool tape_uuid_is_valid(tape_uuid uuid);
// Return TAPE_INVALID for non-v7 identifiers. Outputs are unchanged on error.
[[nodiscard]] tape_status tape_uuid_timestamp_ms(tape_uuid uuid, uint64_t *out);

#ifdef __cplusplus
}
#endif
