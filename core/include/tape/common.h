#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
  const char *data;
  size_t size; // byte count in UTF-8, no NUL terminator required
} tape_string_view;

typedef struct {
  const uint8_t *data;
  size_t size;
} tape_bytes_view;

typedef uint32_t tape_topic_id;

// Both bounds are inclusive.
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
  TAPE_STOP, // valid end-of-recording token in the index
  TAPE_ALREADY_EXISTS,
} tape_status;

typedef struct {
  uint64_t publish_ts; // nanoseconds
  uint64_t source_ts;  // nanoseconds
  tape_bytes_view payload;
} tape_message;
