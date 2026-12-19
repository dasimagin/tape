#include "core/src/meta_internal.h"

#include <stdlib.h>
#include <string.h>

static int compare_id(const void *a, const void *b) {
  uint32_t x = *(const uint32_t *)a;
  uint32_t y = *(const uint32_t *)b;
  return (x > y) - (x < y);
}

static int compare_name(const void *a, const void *b) {
  const tape_string_view *x = a;
  const tape_string_view *y = b;
  if (x->size != y->size) {
    return x->size < y->size ? -1 : 1;
  }
  return memcmp(x->data, y->data, x->size);
}

static bool unique_ids(uint32_t *ids, size_t count) {
  qsort(ids, count, sizeof *ids, compare_id);
  for (size_t i = 1; i < count; ++i) {
    if (ids[i] == ids[i - 1]) {
      return false;
    }
  }
  return true;
}

// Sort scratch keys only. Descriptor order in the caller's arrays is
// significant.
static tape_status check_keys(const tape_meta *meta) {
  size_t n = meta->type_count > meta->topic_count ? meta->type_count
                                                  : meta->topic_count;
  if (!n) {
    return TAPE_OK;
  }
  if (!meta->type_count) {
    return TAPE_INVALID;
  }
  uint32_t *ids = calloc(n, sizeof *ids);
  if (!ids) {
    return TAPE_NO_MEMORY;
  }
  for (size_t i = 0; i < meta->type_count; ++i) {
    ids[i] = meta->types[i].id;
  }
  bool valid = unique_ids(ids, meta->type_count);
  for (size_t i = 0; valid && i < meta->topic_count; ++i) {
    valid = bsearch(&meta->topics[i].type_id, ids, meta->type_count,
                    sizeof *ids, compare_id) != nullptr;
  }
  for (size_t i = 0; i < meta->topic_count; ++i) {
    ids[i] = meta->topics[i].id;
  }
  valid = valid && unique_ids(ids, meta->topic_count);
  for (size_t i = 0; valid && i < meta->index_segment_count; ++i) {
    valid = bsearch(&meta->index_segments[i].topic_id, ids, meta->topic_count,
                    sizeof *ids, compare_id) != nullptr;
  }
  free(ids);
  if (!valid) {
    return TAPE_INVALID;
  }
  if (meta->topic_count < 2) {
    return TAPE_OK;
  }

  tape_string_view *names = calloc(meta->topic_count, sizeof *names);
  if (!names) {
    return TAPE_NO_MEMORY;
  }
  for (size_t i = 0; i < meta->topic_count; ++i) {
    names[i] = meta->topics[i].name;
  }
  qsort(names, meta->topic_count, sizeof *names, compare_name);
  for (size_t i = 1; i < meta->topic_count; ++i) {
    if (compare_name(&names[i - 1], &names[i]) == 0) {
      valid = false;
      break;
    }
  }
  free(names);
  return valid ? TAPE_OK : TAPE_INVALID;
}

static bool add_record(size_t *total, size_t fixed, size_t name,
                       size_t encoding, size_t schema) {
  if (name > UINT32_MAX - fixed || encoding > UINT32_MAX - fixed - name ||
      schema > UINT32_MAX - fixed - name - encoding) {
    return false;
  }
  size_t payload = fixed + name + encoding + schema;
  if (*total > SIZE_MAX - META_RECORD_HEADER_SIZE ||
      payload > SIZE_MAX - META_RECORD_HEADER_SIZE - *total) {
    return false;
  }
  *total += META_RECORD_HEADER_SIZE + payload;
  return true;
}

tape_status meta_add_type_size(const tape_type_descriptor *type,
                               size_t *total) {
  if (!type || !type->name.size || !type->name.data || !type->encoding.size ||
      !type->encoding.data || (type->schema.size && !type->schema.data)) {
    return TAPE_INVALID;
  }
  if (!add_record(total, META_TYPE_FIXED, type->name.size, type->encoding.size,
                  type->schema.size)) {
    return TAPE_OVERFLOW;
  }
  return memchr(type->encoding.data, 0, type->encoding.size) ? TAPE_INVALID
                                                             : TAPE_OK;
}

tape_status meta_add_topic_size(const tape_topic_descriptor *topic,
                                size_t *total) {
  if (!topic || !topic->name.data || !topic->name.size ||
      topic->compression > TAPE_COMPRESSION_ZSTD) {
    return TAPE_INVALID;
  }
  return add_record(total, META_TOPIC_FIXED, topic->name.size, 0, 0)
             ? TAPE_OK
             : TAPE_OVERFLOW;
}

tape_status meta_validate(const tape_meta *meta, size_t *encoded_size) {
  if (!meta || !tape_uuid_is_valid(meta->uuid) ||
      (meta->type_count && !meta->types) ||
      (meta->topic_count && !meta->topics) ||
      (meta->index_segment_count &&
       (!meta->index_segments || !meta->topic_count))) {
    return TAPE_INVALID;
  }
  size_t total = sizeof meta->uuid.bytes;
  for (size_t i = 0; i < meta->type_count; ++i) {
    tape_status status = meta_add_type_size(&meta->types[i], &total);
    if (status != TAPE_OK) {
      return status;
    }
  }
  for (size_t i = 0; i < meta->topic_count; ++i) {
    tape_status status = meta_add_topic_size(&meta->topics[i], &total);
    if (status != TAPE_OK) {
      return status;
    }
  }
  uint64_t end = 0;
  for (size_t i = 0; i < meta->index_segment_count; ++i) {
    const tape_index_segment *s = &meta->index_segments[i];
    if (!valid_segment(s) || s->offset < end) {
      return TAPE_INVALID;
    }
    end = s->offset + s->length;
    if (!add_record(&total, META_SEGMENT_SIZE, 0, 0, 0)) {
      return TAPE_OVERFLOW;
    }
  }
  tape_status status = check_keys(meta);
  if (status == TAPE_OK) {
    *encoded_size = total;
  }
  return status;
}

tape_status tape_meta_encoded_size(const tape_meta *meta, size_t *size) {
  if (!size) {
    return TAPE_INVALID;
  }
  *size = 0;
  return meta_validate(meta, size);
}

tape_status tape_meta_plan_index_read(const tape_meta *meta,
                                      uint64_t index_size, tape_topic_id topic,
                                      tape_timeline timeline,
                                      tape_time_range time, tape_range_fn visit,
                                      void *context) {
  if (!meta || !visit || time.min > time.max ||
      (timeline != TAPE_PUBLISH_TIME && timeline != TAPE_SOURCE_TIME) ||
      (meta->index_segment_count && !meta->index_segments)) {
    return TAPE_INVALID;
  }

  // Cut out only ranges known to be irrelevant. Adjacent reads stay merged.
  if (index_size < sizeof(tape_uuid)) {
    return TAPE_TRUNCATED;
  }
  const uint64_t covered = covered_end(meta, topic, index_size);
  uint64_t start = sizeof(tape_uuid);
  uint64_t end = start;
  for (size_t i = 0; i < meta->index_segment_count; ++i) {
    const tape_index_segment *s = &meta->index_segments[i];
    if (!valid_segment(s) || s->offset < end) {
      return TAPE_INVALID;
    }
    uint64_t previous = end;
    end = s->offset + s->length;
    if (end > index_size) {
      break;
    }
    tape_time_range bounds =
        timeline == TAPE_PUBLISH_TIME ? s->publish : s->source;
    bool match = s->topic_id == topic && bounds.min <= time.max &&
                 time.min <= bounds.max;
    // Before the coverage boundary the gap preceding this segment is
    // irrelevant.
    uint64_t skip = s->offset < covered ? previous : s->offset;
    uint64_t until = match ? s->offset : end;
    if (skip == until) {
      continue;
    }
    if (start < skip) {
      tape_status status = visit(context, start, skip - start);
      if (status != TAPE_OK) {
        return status;
      }
    }
    start = until;
  }
  return start < index_size ? visit(context, start, index_size - start)
                            : TAPE_OK;
}
