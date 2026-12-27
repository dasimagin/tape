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

typedef int64_t tape_ssize; // byte count or a negative error
typedef uint32_t tape_type_id;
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
  TAPE_CORRUPTED = 2,
  TAPE_TOO_LARGE = 3,
  TAPE_NO_MEMORY = 4,
  TAPE_IO_ERROR = 5,
  TAPE_EOF = 6,
  TAPE_ALREADY_EXISTS = 7,
  TAPE_UNSUPPORTED = 8, // unknown format version
  TAPE_NEED_CHUNK = 9,  // the query needs a chunk of data to continue
} tape_status;

typedef struct {
  tape_topic_id topic_id;
  tape_timestamp publish_ts;
  tape_timestamp source_ts;
  tape_bytes_view payload;
} tape_message;
