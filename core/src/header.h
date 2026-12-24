#pragma once

#include "core/src/io_internal.h"

#include <string.h>

constexpr uint8_t META_MAGIC[] = u8"\x89TAPE_META\r\n";
constexpr uint8_t INDEX_MAGIC[] = u8"\x89TAPE_INDX\r\n";
constexpr uint8_t DATA_MAGIC[] = u8"\x89TAPE_DATA\r\n";

constexpr size_t MAGIC_SIZE = 12;

static_assert(sizeof(META_MAGIC) == MAGIC_SIZE + 1);
static_assert(sizeof(INDEX_MAGIC) == MAGIC_SIZE + 1);
static_assert(sizeof(DATA_MAGIC) == MAGIC_SIZE + 1);

constexpr uint32_t FORMAT_VERSION = 1;

typedef struct {
  uint8_t magic[MAGIC_SIZE];
  uint32_t version;
  tape_uuid uuid;
} file_header;
static_assert(sizeof(file_header) == 32);

static inline tape_status write_header(
    const uint8_t* const magic,
    const tape_uuid uuid,
    const tape_write_fn write,
    void* const context) {
  file_header header = {
      .version = FORMAT_VERSION,
      .uuid = uuid,
  };
  memcpy(header.magic, magic, sizeof(header.magic));
  return send_all(write, context, &header, sizeof(header)) ? TAPE_OK : TAPE_IO_ERROR;
}

static inline tape_status read_header(
    const uint8_t* const magic,
    const tape_bytes_view bytes,
    tape_uuid* const uuid) {
  file_header header;
  if (bytes.size < sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  memcpy(&header, bytes.data, sizeof(header));
  if (memcmp(header.magic, magic, sizeof(header.magic))) {
    return TAPE_CORRUPTED;
  }
  if (header.version != FORMAT_VERSION) {
    return TAPE_UNSUPPORTED;
  }
  if (!tape_uuid_is_valid(header.uuid)) {
    return TAPE_CORRUPTED;
  }
  *uuid = header.uuid;
  return TAPE_OK;
}
