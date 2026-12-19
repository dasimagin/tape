#pragma once

#include <tape/core/common.h>

// Shared file header, in RFC 9562 byte order.
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

#ifdef __cplusplus
extern "C" {
#endif

[[nodiscard]] tape_status tape_uuid_generate(tape_uuid* const out);
bool tape_uuid_is_valid(const tape_uuid uuid);
[[nodiscard]] tape_status tape_uuid_timestamp_ms(const tape_uuid uuid, uint64_t* const out);

#ifdef __cplusplus
}
#endif
