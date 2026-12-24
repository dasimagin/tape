#pragma once

#include "core/src/index/common.h"
#include <tape/core/io.h>

typedef struct {
  tape_output output;
} tape_index_writer;

// Write initial header, close even on failure.
[[nodiscard]] tape_status tape_index_writer_open(
    const tape_uuid uuid,
    const tape_output output,
    tape_index_writer* const out);

// Write the chunk to data first.
[[nodiscard]] tape_status tape_index_writer_append(
    const tape_index_writer* const writer,
    const tape_chunk_descriptor* const chunk);

void tape_index_writer_close(tape_index_writer* const writer);
