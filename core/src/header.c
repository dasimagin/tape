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

static bool has_magic(const file_header* const header, const uint8_t* const magic) {
  return !memcmp(header->magic, magic, sizeof(header->magic));
}

tape_status tape_header_read(const tape_bytes_view bytes, tape_header* const out) {
  if (!out) {
    return TAPE_INVALID;
  }
  file_header header;
  if (bytes.size < sizeof(header)) {
    return TAPE_CORRUPTED;
  }
  memcpy(&header, bytes.data, sizeof(header));
  tape_file_type type;
  if (has_magic(&header, META_MAGIC)) {
    type = TAPE_FILE_META;
  } else if (has_magic(&header, INDEX_MAGIC)) {
    type = TAPE_FILE_INDEX;
  } else if (has_magic(&header, DATA_MAGIC)) {
    type = TAPE_FILE_DATA;
  } else {
    return TAPE_CORRUPTED;
  }
  if (header.version != FORMAT_VERSION) {
    return TAPE_UNSUPPORTED;
  }
  if (!tape_uuid_is_valid(header.uuid)) {
    return TAPE_CORRUPTED;
  }
  *out = (tape_header){
      .type = type,
      .version = header.version,
      .uuid = header.uuid,
  };
  return TAPE_OK;
}

bool tape_header_match(const tape_header a, const tape_header b) {
  return a.version == b.version && !memcmp(a.uuid.bytes, b.uuid.bytes, sizeof(a.uuid.bytes));
}
