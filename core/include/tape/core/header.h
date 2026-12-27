#pragma once

#include <tape/core/common.h>
#include <tape/core/uuid.h>

// Size of the header at the start of each file.
constexpr size_t TAPE_HEADER_SIZE = 32;

typedef enum : uint8_t {
  TAPE_FILE_META = 0,
  TAPE_FILE_INDEX = 1,
  TAPE_FILE_DATA = 2,
} tape_file_type;

typedef struct {
  tape_file_type type;
  uint32_t version;
  tape_uuid uuid;
} tape_header;

#ifdef __cplusplus
extern "C" {
#endif

// Read the header from the first TAPE_HEADER_SIZE bytes of a file.
[[nodiscard]] tape_status tape_header_read(const tape_bytes_view bytes, tape_header* const out);

// Check that two files belong to the same recording. The types are ignored.
bool tape_header_match(const tape_header a, const tape_header b);

#ifdef __cplusplus
}
#endif
