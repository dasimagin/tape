#pragma once

#include "core/meta.h"

enum {
    META_TYPE = 1,
    META_TOPIC = 2,
    META_INDEX_SEGMENT = 3,
    META_RECORD_HEADER_SIZE = 5,
    META_TYPE_FIXED = 14,
    META_TOPIC_FIXED = 12,
    META_SEGMENT_SIZE = 52,
};

static inline bool valid_segment(const tape_index_segment *s) {
    return s && s->offset >= sizeof(tape_uuid) && s->length && s->length <= UINT64_MAX - s->offset &&
           s->publish.min <= s->publish.max && s->source.min <= s->source.max;
}

// Validate the entire descriptor set before exposing or writing any records.
tape_status meta_validate(const tape_meta *meta, size_t *encoded_size);
