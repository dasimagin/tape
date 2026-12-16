#include "core/meta_internal.h"

#include <stdlib.h>
#include <string.h>
#include <string.h>

// Only stream input needs owned payloads. Buffer reads borrow all field data.
typedef struct block {
    struct block *next;
    uint8_t bytes[];
} block;

typedef struct {
    tape_meta view;  // First member, returned to the caller.
    block *blocks;
    tape_type_descriptor *types;
    tape_topic_descriptor *topics;
    tape_index_segment *segments;
    size_t type_capacity;
    size_t topic_capacity;
    size_t segment_capacity;
} decoded_meta;

void tape_meta_free(const tape_meta *meta) {
    if (!meta) return;
    decoded_meta *result = (decoded_meta *)meta;
    while (result->blocks) {
        block *next = result->blocks->next;
        free(result->blocks);
        result->blocks = next;
    }
    free(result->types);
    free(result->topics);
    free(result->segments);
    free(result);
}

static uint32_t load_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t load_u64(const uint8_t *p) {
    return load_u32(p) | (uint64_t)load_u32(p + 4) << 32;
}

static void *grow(void *data, size_t *capacity, size_t width) {
    if (*capacity > SIZE_MAX / width / 2) return nullptr;
    size_t n = *capacity ? *capacity * 2 : 8;
    void *next = realloc(data, n * width);
    if (next) *capacity = n;
    return next;
}

static tape_status parse_record(decoded_meta *result, uint8_t kind, tape_bytes payload) {
    tape_meta *meta = &result->view;
    const uint8_t *p = payload.data;
    if (kind == META_TYPE) {
        // id:u32, encoding:u16, name_size:u32, name, schema_size:u32, schema
        if (payload.size < META_TYPE_FIXED) return TAPE_INVALID;
        size_t name_size = load_u32(p + 6);
        if (name_size > payload.size - META_TYPE_FIXED) return TAPE_INVALID;
        size_t schema_size = load_u32(p + 10 + name_size);
        if (schema_size != payload.size - META_TYPE_FIXED - name_size) return TAPE_INVALID;

        if (meta->type_count == result->type_capacity) {
            void *types = grow(result->types, &result->type_capacity, sizeof *result->types);
            if (!types) return TAPE_NO_MEMORY;
            result->types = types;
        }
        result->types[meta->type_count++] = (tape_type_descriptor){
            .id = load_u32(p),
            .encoding = (tape_encoding)(p[4] | p[5] << 8),
            .name = {(const char *)p + 10, name_size},
            .schema = {schema_size ? p + META_TYPE_FIXED + name_size : nullptr, schema_size},
        };
        return TAPE_OK;
    }
    if (kind == META_TOPIC) {
        // id:u32, type_id:u32, name_size:u32, name
        if (payload.size < META_TOPIC_FIXED ||
            load_u32(p + 8) != payload.size - META_TOPIC_FIXED) return TAPE_INVALID;
        if (meta->topic_count == result->topic_capacity) {
            void *topics = grow(result->topics, &result->topic_capacity, sizeof *result->topics);
            if (!topics) return TAPE_NO_MEMORY;
            result->topics = topics;
        }
        result->topics[meta->topic_count++] = (tape_topic_descriptor){
            .id = load_u32(p),
            .type_id = load_u32(p + 4),
            .name = {(const char *)p + META_TOPIC_FIXED, payload.size - META_TOPIC_FIXED},
        };
        return TAPE_OK;
    }
    if (kind == META_INDEX_SEGMENT) {
        if (payload.size != META_SEGMENT_SIZE) return TAPE_INVALID;
        if (meta->index_segment_count == result->segment_capacity) {
            void *items = grow(result->segments, &result->segment_capacity,
                               sizeof *result->segments);
            if (!items) return TAPE_NO_MEMORY;
            result->segments = items;
        }
        result->segments[meta->index_segment_count++] = (tape_index_segment){
            .topic_id = load_u32(p),
            .offset = load_u64(p + 4),
            .length = load_u64(p + 12),
            .publish = {load_u64(p + 20), load_u64(p + 28)},
            .source = {load_u64(p + 36), load_u64(p + 44)},
        };
        return TAPE_OK;
    }
    return TAPE_INVALID;
}

static tape_status finish(decoded_meta *result, tape_status status, bool allow_partial_tail,
                          const tape_meta **out) {
    if (allow_partial_tail && status == TAPE_TRUNCATED)
        status = TAPE_OK;
    if (status == TAPE_OK) {
        result->view.types = result->types;
        result->view.topics = result->topics;
        result->view.index_segments = result->segments;
        size_t size;
        status = meta_validate(&result->view, &size);
    }
    if (status == TAPE_OK) *out = &result->view;
    else tape_meta_free(&result->view);
    return status;
}

static tape_status read_buffer(tape_bytes buffer, bool allow_partial_tail, const tape_meta **out) {
    if (!out) return TAPE_INVALID;
    *out = nullptr;
    if (buffer.size && !buffer.data) return TAPE_INVALID;
    tape_uuid uuid;
    if (buffer.size < sizeof uuid.bytes) return TAPE_TRUNCATED;
    memcpy(uuid.bytes, buffer.data, sizeof uuid.bytes);
    if (!tape_uuid_is_v4(uuid)) return TAPE_INVALID;
    buffer.data += sizeof uuid.bytes;
    buffer.size -= sizeof uuid.bytes;
    decoded_meta *result = calloc(1, sizeof *result);
    if (!result) return TAPE_NO_MEMORY;
    result->view.uuid = uuid;
    tape_status status = TAPE_OK;
    while (buffer.size) {
        if (buffer.size < META_RECORD_HEADER_SIZE) {
            status = TAPE_TRUNCATED;
            break;
        }
        size_t size = load_u32(buffer.data + 1);
        if (size > buffer.size - META_RECORD_HEADER_SIZE) {
            status = TAPE_TRUNCATED;
            break;
        }
        tape_bytes payload = {buffer.data + META_RECORD_HEADER_SIZE, size};
        status = parse_record(result, buffer.data[0], payload);
        if (status != TAPE_OK) break;
        buffer.data += META_RECORD_HEADER_SIZE + size;
        buffer.size -= META_RECORD_HEADER_SIZE + size;
    }
    return finish(result, status, allow_partial_tail, out);
}

tape_status tape_meta_read_buffer(tape_bytes buffer, const tape_meta **out) {
    return read_buffer(buffer, false, out);
}

tape_status tape_meta_read_buffer_prefix(tape_bytes buffer, const tape_meta **out) {
    return read_buffer(buffer, true, out);
}

static tape_status read_exact(tape_read_fn read, void *context, uint8_t *dst,
                              size_t size, bool *eof) {
    size_t offset = 0;
    while (offset < size) {
        size_t n = read(context, dst + offset, size - offset);
        if (n == SIZE_MAX || n > size - offset) return TAPE_IO_ERROR;
        if (!n) {
            if (!eof || offset) return TAPE_TRUNCATED;
            *eof = true;
            break;
        }
        offset += n;
    }
    return TAPE_OK;
}

// Grow with bytes received instead of allocating a full untrusted record up front.
static tape_status read_payload(decoded_meta *result, tape_read_fn read, void *context,
                                uint8_t kind, size_t size) {
    if (!size || kind < META_TYPE || kind > META_INDEX_SEGMENT)
        return TAPE_INVALID;
    if (kind == META_INDEX_SEGMENT) {
        uint8_t bytes[META_SEGMENT_SIZE];
        if (size != sizeof bytes) return TAPE_INVALID;
        tape_status status = read_exact(read, context, bytes, size, nullptr);
        if (status != TAPE_OK) return status;
        return parse_record(result, kind, (tape_bytes){bytes, size});
    }
    if (size > SIZE_MAX - sizeof(block)) return TAPE_OVERFLOW;
    block *payload = nullptr;
    size_t offset = 0;
    while (offset < size) {
        size_t step = offset ? offset : 4096;
        if (step > size - offset) step = size - offset;
        block *next = realloc(payload, sizeof(block) + offset + step);
        if (!next) {
            free(payload);
            return TAPE_NO_MEMORY;
        }
        payload = next;
        tape_status status = read_exact(read, context, payload->bytes + offset, step, nullptr);
        if (status != TAPE_OK) {
            free(payload);
            return status;
        }
        offset += step;
    }
    payload->next = result->blocks;
    result->blocks = payload;
    return parse_record(result, kind, (tape_bytes){payload->bytes, size});
}

static tape_status read_stream(tape_read_fn read, void *context, bool allow_partial_tail,
                               const tape_meta **out) {
    if (!out) return TAPE_INVALID;
    *out = nullptr;
    if (!read) return TAPE_INVALID;
    tape_uuid uuid;
    tape_status status = read_exact(read, context, uuid.bytes, sizeof uuid.bytes, nullptr);
    if (status != TAPE_OK) return status;
    if (!tape_uuid_is_v4(uuid)) return TAPE_INVALID;
    decoded_meta *result = calloc(1, sizeof *result);
    if (!result) return TAPE_NO_MEMORY;
    result->view.uuid = uuid;
    while (true) {
        uint8_t header[META_RECORD_HEADER_SIZE];
        bool eof = false;
        status = read_exact(read, context, header, sizeof header, &eof);
        if (status != TAPE_OK || eof) break;
        status = read_payload(result, read, context, header[0], load_u32(header + 1));
        if (status != TAPE_OK) break;
    }
    return finish(result, status, allow_partial_tail, out);
}

tape_status tape_meta_read_stream(tape_read_fn read, void *context, const tape_meta **out) {
    return read_stream(read, context, false, out);
}

tape_status tape_meta_read_stream_prefix(tape_read_fn read, void *context, const tape_meta **out) {
    return read_stream(read, context, true, out);
}
