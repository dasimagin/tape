#pragma once

#include "core/src/header.h"
#include "core/src/meta.h"

enum {
  META_TYPE = 1,
  META_TOPIC = 2,
  META_RECORD_HEADER_SIZE = 5,
  META_TYPE_FIXED = 16,
  META_TOPIC_FIXED = 14,
};

// Validate one record and add its encoded size to the running total.
tape_status meta_add_type_size(const tape_type_descriptor* const type, size_t* const total);
tape_status meta_add_topic_size(const tape_topic_descriptor* const topic, size_t* const total);

// Validate the entire descriptor set before exposing or writing any records.
tape_status meta_validate(const tape_meta* const meta);
