#pragma once

#include "core/src/meta/common.h"
#include <tape/core/io.h>

typedef struct {
  tape_meta meta;
  tape_output output;
} tape_meta_writer;

// Write initial header, close even on failure.
[[nodiscard]] tape_status tape_meta_writer_open(
    const tape_uuid uuid,
    const tape_output output,
    tape_meta_writer* const out);

// Set *id to the existing ID on TAPE_ALREADY_EXISTS.
[[nodiscard]] tape_status tape_meta_writer_add_type(
    tape_meta_writer* const writer,
    const tape_string_view name,
    const tape_string_view encoding,
    const tape_bytes_view schema,
    tape_type_id* const id);

// Set *id to the existing ID on TAPE_ALREADY_EXISTS.
[[nodiscard]] tape_status tape_meta_writer_add_topic(
    tape_meta_writer* const writer,
    const tape_string_view name,
    const tape_type_id type_id,
    const tape_compression compression,
    tape_topic_id* const id);

void tape_meta_writer_close(tape_meta_writer* const writer);
