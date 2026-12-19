#pragma once

#include "core/src/meta.h"

enum {
  META_TYPE = 1,
  META_TOPIC = 2,
  META_INDEX_SEGMENT = 3,
  META_RECORD_HEADER_SIZE = 5,
  META_TYPE_FIXED = 16,
  META_TOPIC_FIXED = 14,
  META_SEGMENT_SIZE = 52,
};

static inline bool valid_segment(const tape_index_segment *s) {
  return s && s->offset >= sizeof(tape_uuid) && s->length &&
         (s->offset - sizeof(tape_uuid)) % TAPE_INDEX_ENTRY_SIZE == 0 &&
         s->length % TAPE_INDEX_ENTRY_SIZE == 0 &&
         s->length <= UINT64_MAX - s->offset &&
         s->publish.min <= s->publish.max && s->source.min <= s->source.max;
}

// A newer meta snapshot may reference entries not yet visible in index.
static inline uint64_t covered_end(const tape_meta *meta, tape_topic_id topic,
                                   uint64_t size) {
  for (size_t i = meta->index_segment_count; i; --i) {
    const tape_index_segment *s = &meta->index_segments[i - 1];
    if (s->topic_id == topic && s->offset <= size &&
        s->length <= size - s->offset) {
      return s->offset + s->length;
    }
  }
  return sizeof(tape_uuid);
}

// Validate one record and add its encoded size to the running total.
tape_status meta_add_type_size(const tape_type_descriptor *type, size_t *total);
tape_status meta_add_topic_size(const tape_topic_descriptor *topic,
                                size_t *total);

// Validate the entire descriptor set before exposing or writing any records.
tape_status meta_validate(const tape_meta *meta, size_t *encoded_size);
