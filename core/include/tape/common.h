#pragma once

#include <stddef.h>
#include <stdint.h>

// Shared file header, in RFC 9562 byte order.
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

typedef struct {
  const char *data;
  size_t size; // UTF-8 byte count, no NUL terminator required.
} tape_string_view;

typedef struct {
  const uint8_t *data;
  size_t size;
} tape_bytes;

typedef uint32_t tape_topic_id;

typedef struct {
  uint64_t min;
  uint64_t max;
} tape_time_range;

typedef enum {
  TAPE_PUBLISH_TIME,
  TAPE_SOURCE_TIME,
} tape_timeline;

typedef enum {
  TAPE_OK,
  TAPE_INVALID,
  TAPE_TRUNCATED,
  TAPE_NO_SPACE,
  TAPE_OVERFLOW,
  TAPE_NO_MEMORY,
  TAPE_IO_ERROR,
  TAPE_EOF,
  TAPE_STOP, // Valid end-of-recording token in the index.
} tape_status;

typedef struct {
  uint64_t publish_ts;
  uint64_t source_ts;
  tape_bytes payload;
} tape_message;

#ifdef __cplusplus
extern "C" {
#endif

// Generate a UUIDv7 using the system clock and 74 random bits.
[[nodiscard]] tape_status tape_uuid_generate(tape_uuid *out);
uint8_t tape_uuid_version(tape_uuid uuid);
// Return the variant prefix as an integer (0, 2, 6 or 7). RFC 9562 uses 2.
uint8_t tape_uuid_variant(tape_uuid uuid);
// Return TAPE_INVALID for non-v7 identifiers. Outputs are unchanged on error.
[[nodiscard]] tape_status tape_uuid_timestamp_ms(tape_uuid uuid, uint64_t *out);

#ifdef __cplusplus
}
#endif

static inline bool tape_uuid_is_v4(tape_uuid uuid) {
  return tape_uuid_version(uuid) == 4 && tape_uuid_variant(uuid) == 2;
}

static inline bool tape_uuid_is_v7(tape_uuid uuid) {
  return tape_uuid_version(uuid) == 7 && tape_uuid_variant(uuid) == 2;
}
