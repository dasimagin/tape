#pragma once

#include <tape/core/common.h>

// Shared file header, in RFC 9562 byte order.
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

#ifdef __cplusplus
extern "C" {
#endif

[[nodiscard]] tape_status tape_uuid_generate(tape_uuid *out);
bool tape_uuid_is_valid(tape_uuid uuid);
[[nodiscard]] tape_status tape_uuid_timestamp_ms(tape_uuid uuid, uint64_t *out);

#ifdef __cplusplus
}
#endif
