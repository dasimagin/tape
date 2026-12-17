#pragma once

#include "core/src/data.h"
#include "core/src/io_internal.h"

#include <lz4.h>
#include <zstd.h>

#include <stdlib.h>
#include <string.h>

static inline bool data_valid_meta(const tape_meta *meta) {
  return meta && tape_uuid_supported(meta->uuid) &&
         (!meta->topic_count || meta->topics);
}

static inline const tape_topic_descriptor *find_topic(const tape_meta *meta,
                                                      tape_topic_id id) {
  for (size_t i = 0; i < meta->topic_count; ++i) {
    if (meta->topics[i].id == id) {
      return &meta->topics[i];
    }
  }
  return nullptr;
}

static inline bool reserve_bytes(tape_workspace *workspace, size_t size) {
  if (size <= workspace->capacity) {
    return true;
  }
  uint8_t *data = realloc(workspace->data, size);
  if (!data) {
    return false;
  }
  workspace->data = data;
  workspace->capacity = size;
  return true;
}

static inline void include_time(tape_time_range *range, uint64_t value) {
  if (value < range->min) {
    range->min = value;
  }
  if (value > range->max) {
    range->max = value;
  }
}
