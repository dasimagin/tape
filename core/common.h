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
    TAPE_CHECKSUM_ERROR,
    TAPE_STOP,  // Valid end-of-recording token in the index.
} tape_status;

// Transfer up to size bytes. Short transfers are allowed. Return SIZE_MAX
// on error. Zero means EOF on read and failure on write.
typedef size_t (*tape_read_fn)(void *context, uint8_t *data, size_t size);
typedef size_t (*tape_write_fn)(void *context, const uint8_t *data, size_t size);

enum { TAPE_INDEX_ENTRY_SIZE = 64 };
