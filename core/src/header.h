#pragma once

#include "core/src/io.h"
#include "core/src/uuid.h"
#include <tape/core/header.h>

constexpr size_t MAGIC_SIZE = 12;

constexpr uint8_t META_MAGIC[] = u8"\x89TAPE_META\r\n";
constexpr uint8_t INDEX_MAGIC[] = u8"\x89TAPE_INDX\r\n";
constexpr uint8_t DATA_MAGIC[] = u8"\x89TAPE_DATA\r\n";

static_assert(sizeof(META_MAGIC) == MAGIC_SIZE + 1);
static_assert(sizeof(INDEX_MAGIC) == MAGIC_SIZE + 1);
static_assert(sizeof(DATA_MAGIC) == MAGIC_SIZE + 1);

constexpr uint32_t FORMAT_VERSION = 1;

typedef struct {
  uint8_t magic[MAGIC_SIZE];
  uint32_t version;
  tape_uuid uuid;
} file_header;

static_assert(sizeof(file_header) == TAPE_HEADER_SIZE);

[[nodiscard]] tape_status tape_write_header(
    const uint8_t* const magic,
    const tape_uuid uuid,
    const tape_output output);
