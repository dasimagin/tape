#pragma once

#include <stddef.h>
#include <stdint.h>

// Shared file header, in RFC 9562 byte order.
typedef struct {
    uint8_t bytes[16];
} tape_uuid;

static inline bool tape_uuid_is_v4(tape_uuid uuid) {
    return (uuid.bytes[6] & 0xf0) == 0x40 && (uuid.bytes[8] & 0xc0) == 0x80;
}

// Borrowed views. The caller owns the backing storage.
typedef struct {
    const char *data;
    size_t size;  // UTF-8 byte count. No NUL terminator required.
} tape_string_view;

typedef struct {
    const uint8_t *data;
    size_t size;
} tape_bytes;
