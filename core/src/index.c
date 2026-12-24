#include "core/src/index.h"
#include "core/src/header.h"
#include "core/src/io_internal.h"

static bool valid_entry(const tape_chunk_descriptor* const e) {
  return e
      && e->offset >= sizeof(file_header)
      && e->length
      && e->length <= UINT64_MAX - e->offset
      && e->publish.min <= e->publish.max
      && e->source.min <= e->source.max;
}

tape_status tape_index_decode_entry(const tape_bytes_view bytes, tape_chunk_descriptor* const out) {
  if (!out || (!bytes.data && bytes.size)) {
    return TAPE_INVALID;
  }
  if (bytes.size < TAPE_INDEX_ENTRY_SIZE) {
    return TAPE_CORRUPTED;
  }
  const uint8_t* const p = bytes.data;
  const tape_chunk_descriptor entry = {
      .topic_id = load_u32(p),
      .offset = load_u64(p + 4),
      .length = load_u64(p + 12),
      .publish = {load_u64(p + 20), load_u64(p + 28)},
      .source = {load_u64(p + 36), load_u64(p + 44)},
      .message_count = load_u64(p + 52),
  };
  if (!valid_entry(&entry)) {
    return TAPE_CORRUPTED;
  }
  *out = entry;
  return TAPE_OK;
}
