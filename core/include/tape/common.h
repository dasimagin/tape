#pragma once

#include <stddef.h>
#include <stdint.h>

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
