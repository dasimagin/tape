#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
  const char* data;
  size_t size; // byte count in UTF-8, no null terminator required
} tape_string_view;

typedef struct {
  const uint8_t* data;
  size_t size;
} tape_bytes_view;

typedef uint32_t tape_topic_id;
typedef uint64_t tape_timestamp; // nanoseconds

// Both bounds are inclusive.
typedef struct {
  tape_timestamp min;
  tape_timestamp max;
} tape_time_range;

typedef enum : uint8_t {
  TAPE_PUBLISH_TIME = 0,
  TAPE_SOURCE_TIME = 1,
} tape_timeline;

typedef enum : uint32_t {
  TAPE_OK = 0,
  TAPE_INVALID = 1,
  TAPE_TRUNCATED = 2,
  TAPE_NO_SPACE = 3,
  TAPE_OVERFLOW = 4,
  TAPE_NO_MEMORY = 5,
  TAPE_IO_ERROR = 6,
  TAPE_EOF = 7,
  TAPE_ALREADY_EXISTS = 8,
} tape_status;

typedef struct {
  tape_timestamp publish_ts;
  tape_timestamp source_ts;
  tape_bytes_view payload;
} tape_message;
