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
  tape_timestamp publish_ts;
  tape_timestamp source_ts;
  tape_bytes_view payload;
} tape_message;
