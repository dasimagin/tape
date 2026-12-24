#pragma once

#include "core/src/meta/common.h"
#include <tape/core/io.h>

typedef struct {
  tape_meta meta;
  uint8_t* bytes; // file contents, names and schemas point here
} tape_meta_reader;

// Load the whole file. Close the reader even on failure.
[[nodiscard]] tape_status tape_meta_reader_open(
    const tape_input* const input,
    tape_meta_reader* const out);

void tape_meta_reader_close(tape_meta_reader* const reader);
