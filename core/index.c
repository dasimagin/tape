#include "core/index.h"
#include "core/io_internal.h"

#include <string.h>

enum { CHECKSUM_OFFSET = TAPE_INDEX_ENTRY_SIZE - 4 };

// Reflected CRC-32C (Castagnoli), four bits per lookup.
static uint32_t crc32c(const uint8_t *data, size_t size) {
    static const uint32_t table[] = {
        0x00000000, 0x105ec76f, 0x20bd8ede, 0x30e349b1,
        0x417b1dbc, 0x5125dad3, 0x61c69362, 0x7198540d,
        0x82f63b78, 0x92a8fc17, 0xa24bb5a6, 0xb21572c9,
        0xc38d26c4, 0xd3d3e1ab, 0xe330a81a, 0xf36e6f75,
    };
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return ~crc;
}

static bool valid_entry(const tape_chunk_descriptor *e) {
    return e && e->offset >= sizeof(tape_uuid) && e->length &&
           e->length <= UINT64_MAX - e->offset &&
           e->publish.min <= e->publish.max && e->source.min <= e->source.max;
}

tape_status tape_index_decode_entry(tape_bytes bytes, tape_chunk_descriptor *out) {
    if (!out || (!bytes.data && bytes.size)) return TAPE_INVALID;
    if (bytes.size < TAPE_INDEX_ENTRY_SIZE) return TAPE_TRUNCATED;
    const uint8_t *p = bytes.data;
    if (load_u32(p + CHECKSUM_OFFSET) != crc32c(p, CHECKSUM_OFFSET))
        return TAPE_CHECKSUM_ERROR;
    static const uint8_t stop[CHECKSUM_OFFSET] = {};
    if (!memcmp(p, stop, sizeof stop)) return TAPE_STOP;
    tape_chunk_descriptor entry = {
        .topic_id = load_u32(p),
        .offset = load_u64(p + 4),
        .length = load_u64(p + 12),
        .publish = {load_u64(p + 20), load_u64(p + 28)},
        .source = {load_u64(p + 36), load_u64(p + 44)},
        .message_count = load_u64(p + 52),
    };
    if (!valid_entry(&entry)) return TAPE_INVALID;
    *out = entry;
    return TAPE_OK;
}

bool tape_index_matches(const tape_chunk_descriptor *entry, tape_topic_id topic,
                        tape_timeline timeline, tape_time_range time) {
    if (!entry || entry->topic_id != topic || time.min > time.max ||
        (timeline != TAPE_PUBLISH_TIME && timeline != TAPE_SOURCE_TIME)) return false;
    tape_time_range bounds = timeline == TAPE_PUBLISH_TIME ? entry->publish : entry->source;
    return bounds.min <= time.max && time.min <= bounds.max;
}

static void encode_entry(const tape_chunk_descriptor *e, uint8_t *p) {
    store_u32(p, e->topic_id);
    store_u64(p + 4, e->offset);
    store_u64(p + 12, e->length);
    store_u64(p + 20, e->publish.min);
    store_u64(p + 28, e->publish.max);
    store_u64(p + 36, e->source.min);
    store_u64(p + 44, e->source.max);
    store_u64(p + 52, e->message_count);
    store_u32(p + CHECKSUM_OFFSET, crc32c(p, CHECKSUM_OFFSET));
}

tape_status tape_index_encode_entry(const tape_chunk_descriptor *entry,
                                    uint8_t *data, size_t capacity) {
    if (!valid_entry(entry) || !data) return TAPE_INVALID;
    if (capacity < TAPE_INDEX_ENTRY_SIZE) return TAPE_NO_SPACE;
    encode_entry(entry, data);
    return TAPE_OK;
}

tape_status tape_index_encoded_size(const tape_index *index, size_t *size) {
    if (!size) return TAPE_INVALID;
    *size = 0;
    if (!index || !tape_uuid_is_v4(index->uuid) || (index->entry_count && !index->entries))
        return TAPE_INVALID;
    if (index->entry_count > (SIZE_MAX - sizeof(tape_uuid)) / TAPE_INDEX_ENTRY_SIZE)
        return TAPE_OVERFLOW;
    uint64_t end = sizeof(tape_uuid);
    for (size_t i = 0; i < index->entry_count; ++i) {
        const tape_chunk_descriptor *entry = &index->entries[i];
        if (!valid_entry(entry) || entry->offset < end) return TAPE_INVALID;
        end = entry->offset + entry->length;
    }
    *size = sizeof(tape_uuid) + index->entry_count * TAPE_INDEX_ENTRY_SIZE;
    return TAPE_OK;
}

tape_status tape_index_write_buffer(const tape_index *index, uint8_t *data,
                                    size_t capacity, size_t *written) {
    if (!written) return TAPE_INVALID;
    *written = 0;
    size_t size;
    tape_status status = tape_index_encoded_size(index, &size);
    if (status != TAPE_OK) return status;
    if (capacity < size) return TAPE_NO_SPACE;
    if (!data) return TAPE_INVALID;
    memcpy(data, index->uuid.bytes, sizeof index->uuid.bytes);
    data += sizeof index->uuid.bytes;
    for (size_t i = 0; i < index->entry_count; ++i) {
        encode_entry(&index->entries[i], data);
        data += TAPE_INDEX_ENTRY_SIZE;
    }
    *written = size;
    return TAPE_OK;
}

tape_status tape_index_append_entry(const tape_chunk_descriptor *entry,
                                    tape_write_fn write, void *context) {
    if (!write || !valid_entry(entry)) return TAPE_INVALID;
    uint8_t record[TAPE_INDEX_ENTRY_SIZE];
    encode_entry(entry, record);
    return send_all(write, context, record, sizeof record) ? TAPE_OK : TAPE_IO_ERROR;
}

tape_status tape_index_write_stream(const tape_index *index, tape_write_fn write, void *context) {
    if (!write) return TAPE_INVALID;
    size_t size;
    tape_status status = tape_index_encoded_size(index, &size);
    if (status != TAPE_OK) return status;
    if (!send_all(write, context, index->uuid.bytes, sizeof index->uuid.bytes))
        return TAPE_IO_ERROR;
    for (size_t i = 0; i < index->entry_count; ++i) {
        status = tape_index_append_entry(&index->entries[i], write, context);
        if (status != TAPE_OK) return status;
    }
    return TAPE_OK;
}

tape_status tape_index_encode_stop(uint8_t *data, size_t capacity) {
    if (!data) return TAPE_INVALID;
    if (capacity < TAPE_INDEX_ENTRY_SIZE) return TAPE_NO_SPACE;
    memset(data, 0, CHECKSUM_OFFSET);
    store_u32(data + CHECKSUM_OFFSET, crc32c(data, CHECKSUM_OFFSET));
    return TAPE_OK;
}

tape_status tape_index_append_stop(tape_write_fn write, void *context) {
    if (!write) return TAPE_INVALID;
    uint8_t record[TAPE_INDEX_ENTRY_SIZE];
    tape_status status = tape_index_encode_stop(record, sizeof record);
    if (status != TAPE_OK) return status;
    return send_all(write, context, record, sizeof record) ? TAPE_OK : TAPE_IO_ERROR;
}
