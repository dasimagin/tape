#pragma once

#include "core/src/io.h"
#include "core/src/uuid.h"

constexpr size_t MAGIC_SIZE = 12;

constexpr uint32_t FORMAT_VERSION = 1;

typedef struct {
  uint8_t magic[MAGIC_SIZE];
  uint32_t version;
  tape_uuid uuid;
} file_header;

static_assert(sizeof(file_header) == 32);

[[nodiscard]] tape_status tape_write_header(
    const uint8_t* const magic,
    const tape_uuid uuid,
    const tape_output output);

// Check the header at the start of bytes and get its UUID.
[[nodiscard]] tape_status tape_read_header(
    const uint8_t* const magic,
    const tape_bytes_view bytes,
    tape_uuid* const uuid);
