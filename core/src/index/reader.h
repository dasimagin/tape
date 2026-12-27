#pragma once

#include "core/src/index/common.h"
#include <tape/core/index_reader.h>

struct tape_index_reader {
  tape_index index;                    // complete after finish
  uint8_t tail[CHUNK_DESCRIPTOR_SIZE]; // start of a chunk cut by the end of a part
  size_t tail_size;
};
