#include "core/src/header.h"
#include "core/src/io.h"

#include <string.h>

tape_status tape_write_header(
    const uint8_t* const magic,
    const tape_uuid uuid,
    const tape_output output) {
  file_header header = {
      .version = FORMAT_VERSION,
      .uuid = uuid,
  };
  memcpy(header.magic, magic, sizeof(header.magic));
  return tape_loop_write(output, &header, sizeof(header)) ? TAPE_OK : TAPE_IO_ERROR;
}

tape_status tape_read_header(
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
