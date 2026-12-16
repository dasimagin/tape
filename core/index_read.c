#include "core/index.h"
#include "core/io_internal.h"

#include <string.h>

tape_status tape_index_read_buffer(tape_bytes buffer, tape_index_reader *reader) {
    if (!reader || (!buffer.data && buffer.size)) return TAPE_INVALID;
    tape_uuid uuid;
    if (buffer.size < sizeof uuid.bytes) return TAPE_TRUNCATED;
    memcpy(uuid.bytes, buffer.data, sizeof uuid.bytes);
    if (!tape_uuid_is_v4(uuid)) return TAPE_INVALID;
    *reader = (tape_index_reader){
        .uuid = uuid,
        .remaining = {buffer.data + sizeof uuid.bytes, buffer.size - sizeof uuid.bytes},
        .data_end = sizeof(tape_uuid),
    };
    return TAPE_OK;
}

tape_status tape_index_read_stream(tape_read_fn read, void *context, tape_index_reader *reader) {
    if (!reader || !read) return TAPE_INVALID;
    tape_uuid uuid;
    tape_status status = read_exact(read, context, uuid.bytes, sizeof uuid.bytes, nullptr);
    if (status != TAPE_OK) return status;
    if (!tape_uuid_is_v4(uuid)) return TAPE_INVALID;
    *reader = (tape_index_reader){
        .uuid = uuid,
        .read = read,
        .context = context,
        .data_end = sizeof(tape_uuid),
    };
    return TAPE_OK;
}

static tape_status read_entry(tape_index_reader *reader, tape_chunk_descriptor *entry) {
    if (reader->read) {
        uint8_t record[TAPE_INDEX_ENTRY_SIZE];
        bool eof = false;
        tape_status status = read_exact(reader->read, reader->context, record, sizeof record, &eof);
        if (status != TAPE_OK) return status;
        if (eof) return TAPE_EOF;
        return tape_index_decode_entry((tape_bytes){record, sizeof record}, entry);
    }
    tape_bytes *bytes = &reader->remaining;
    if (!bytes->size) return TAPE_EOF;
    if (bytes->size < TAPE_INDEX_ENTRY_SIZE) return TAPE_TRUNCATED;
    tape_status status = tape_index_decode_entry(*bytes, entry);
    bytes->data += TAPE_INDEX_ENTRY_SIZE;
    bytes->size -= TAPE_INDEX_ENTRY_SIZE;
    return status;
}

// Only a checksum failure at the very end is eligible for prefix recovery.
// A valid entry never requires a lookahead on a live stream.
static tape_status check_tail(tape_index_reader *reader) {
    if (!reader->read) return reader->remaining.size ? TAPE_CHECKSUM_ERROR : TAPE_EOF;
    uint8_t byte;
    size_t n = reader->read(reader->context, &byte, 1);
    if (n > 1) return TAPE_IO_ERROR;
    return n ? TAPE_CHECKSUM_ERROR : TAPE_EOF;
}

static tape_status next(tape_index_reader *reader, tape_chunk_descriptor *out, bool prefix) {
    if (!reader || !out || !reader->data_end) return TAPE_INVALID;
    if (reader->status != TAPE_OK) return reader->status;
    tape_chunk_descriptor entry;
    tape_status status = read_entry(reader, &entry);
    if (status == TAPE_STOP && reader->remaining.size) status = TAPE_INVALID;
    if (prefix && status == TAPE_TRUNCATED) status = TAPE_EOF;
    if (prefix && status == TAPE_CHECKSUM_ERROR) status = check_tail(reader);
    if (status == TAPE_OK && entry.offset < reader->data_end) status = TAPE_INVALID;
    if (status == TAPE_OK) {
        reader->data_end = entry.offset + entry.length;
        *out = entry;
    }
    reader->status = status;
    return status;
}

tape_status tape_index_next(tape_index_reader *reader, tape_chunk_descriptor *out) {
    return next(reader, out, false);
}

tape_status tape_index_next_prefix(tape_index_reader *reader, tape_chunk_descriptor *out) {
    return next(reader, out, true);
}
