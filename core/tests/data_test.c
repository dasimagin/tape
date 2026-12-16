#include "core/data_file.h"
#include "core/tests/test_helpers.h"

static const tape_type_descriptor type = {.id = 5, .name = {"robot.Imu", 9}};
static const tape_topic_descriptor topics[] = {
    {7, {"/raw", 4}, 5, TAPE_COMPRESSION_NONE},
    {8, {"/lz4", 4}, 5, TAPE_COMPRESSION_LZ4},
    {9, {"/zstd", 5}, 5, TAPE_COMPRESSION_ZSTD},
};

static tape_meta metadata(void) {
    return (tape_meta){uuid, &type, 1, topics, 3, nullptr, 0};
}

static const uint8_t payload[4096] = {1, 0, 2, [4095] = 0xff};
static const tape_message messages[] = {
    {119, 80, {payload, sizeof payload}},
    {100, 110, {}},
    {105, 90, {payload, 3}},
};

static void check_chunk(tape_chunk chunk, tape_chunk_descriptor entry) {
    CHECK(chunk.descriptor.topic_id == entry.topic_id);
    CHECK(chunk.descriptor.offset == entry.offset);
    CHECK(chunk.descriptor.length == entry.length);
    CHECK(chunk.descriptor.publish.min == 100 && chunk.descriptor.publish.max == 119);
    CHECK(chunk.descriptor.source.min == 80 && chunk.descriptor.source.max == 110);
    CHECK(chunk.descriptor.message_count == 3);
    CHECK(chunk.body.size == 3 * 24 + sizeof payload + 3);
    tape_bytes cursor = chunk.body;
    tape_message message;
    for (size_t i = 0; i < 3; ++i) {
        CHECK(tape_message_next(&cursor, &message) == TAPE_OK);
        CHECK(message.publish_ts == messages[i].publish_ts);
        CHECK(message.source_ts == messages[i].source_ts);
        CHECK(message.payload.size == messages[i].payload.size);
        if (message.payload.size)
            CHECK(memcmp(message.payload.data, messages[i].payload.data, message.payload.size) == 0);
    }
    CHECK(tape_message_next(&cursor, &message) == TAPE_EOF);
}

static void wire_format(void) {
    const uint8_t expected[] = {
        7,0,0,0, 0,0,0,0, 1,0,0,0,0,0,0,0,
        27,0,0,0,0,0,0,0, 27,0,0,0,0,0,0,0,
        105,0,0,0,0,0,0,0, 90,0,0,0,0,0,0,0,
        3,0,0,0,0,0,0,0, 1,0,2,
    };
    tape_meta meta = metadata();
    uint8_t bytes[16 + sizeof expected];
    tape_data_writer w;
    CHECK(tape_data_write_buffer(&meta, bytes, sizeof bytes, &w) == TAPE_OK);
    tape_chunk_descriptor entry;
    CHECK(tape_data_append_chunk(&w, 7, messages + 2, 1, &entry) == TAPE_OK);
    CHECK(entry.offset == 16 && entry.length == sizeof expected && w.offset == sizeof bytes);
    CHECK(!memcmp(bytes, uuid.bytes, 16));
    CHECK(!memcmp(bytes + 16, expected, sizeof expected));
    tape_data_writer_close(&w);
    tape_data_reader r;
    CHECK(tape_data_read_buffer(&meta, (tape_bytes){bytes, sizeof bytes}, 27, &r) == TAPE_OK);
    tape_chunk chunk;
    CHECK(tape_data_next(&r, &chunk) == TAPE_OK);
    tape_message message;
    CHECK(tape_message_next(&chunk.body, &message) == TAPE_OK);
    CHECK(message.payload.data == bytes + 16 + 32 + 24);
    tape_data_reader_close(&r);
}

static void round_trip(tape_topic_id topic) {
    tape_meta meta = metadata();
    uint8_t buffer[8192], streamed[8192];
    tape_data_writer w;
    tape_chunk_descriptor entry;
    CHECK(tape_data_write_buffer(&meta, buffer, sizeof buffer, &w) == TAPE_OK);
    CHECK(tape_data_append_chunk(&w, topic, messages, 3, &entry) == TAPE_OK);
    size_t size = w.offset;
    CHECK(entry.offset == 16 && entry.length == size - 16 && entry.topic_id == topic);
    CHECK(entry.message_count == 3 && entry.publish.min == 100 && entry.publish.max == 119);
    CHECK(entry.source.min == 80 && entry.source.max == 110);
    if (topic != 7) CHECK(size < sizeof payload);
    tape_data_writer_close(&w);

    tape_data_reader r;
    tape_chunk chunk;
    CHECK(tape_data_read_buffer(&meta, (tape_bytes){buffer, size}, sizeof buffer, &r) == TAPE_OK);
    CHECK(tape_data_next(&r, &chunk) == TAPE_OK);
    check_chunk(chunk, entry);
    CHECK(tape_data_next(&r, &chunk) == TAPE_EOF);
    CHECK(tape_data_read_indexed(&r, &entry, &chunk) == TAPE_OK);
    check_chunk(chunk, entry);
    tape_data_reader_close(&r);

    stream s = {streamed, size, 0};
    CHECK(tape_data_write_stream(&meta, write_two, &s, &w) == TAPE_OK);
    CHECK(tape_data_append_chunk(&w, topic, messages, 3, &entry) == TAPE_OK);
    CHECK(s.pos == size && memcmp(buffer, streamed, size) == 0);
    tape_data_writer_close(&w);
    s.pos = 0;
    CHECK(tape_data_read_stream(&meta, read_one, &s, sizeof buffer, &r) == TAPE_OK);
    CHECK(s.pos == 16);
    CHECK(tape_data_next(&r, &chunk) == TAPE_OK);
    check_chunk(chunk, entry);
    CHECK(tape_data_next(&r, &chunk) == TAPE_EOF);
    tape_data_reader_close(&r);

    FILE *file = tmpfile();
    CHECK(file);
    CHECK(tape_data_write_file(&meta, file, &w) == TAPE_OK);
    CHECK(tape_data_append_chunk(&w, topic, messages, 3, &entry) == TAPE_OK);
    tape_data_writer_close(&w);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    CHECK(tape_data_read_file(&meta, file, sizeof buffer, &r) == TAPE_OK);
    CHECK(tape_data_read_indexed(&r, &entry, &chunk) == TAPE_OK);
    check_chunk(chunk, entry);
    CHECK(tape_data_next(&r, &chunk) == TAPE_EOF);
    tape_data_reader_close(&r);
    CHECK(fclose(file) == 0);

    // A short destination cannot publish even the chunk header.
    memset(streamed, 0xaa, size);
    CHECK(tape_data_write_buffer(&meta, streamed, size - 1, &w) == TAPE_OK);
    CHECK(tape_data_append_chunk(&w, topic, messages, 3, &entry) == TAPE_NO_SPACE);
    CHECK(w.offset == 16);
    for (size_t i = 16; i < size; ++i) CHECK(streamed[i] == 0xaa);
    tape_data_writer_close(&w);

    for (size_t n = 0; n < size; ++n) {
        tape_status status = tape_data_read_buffer(&meta, (tape_bytes){buffer, n}, sizeof buffer, &r);
        if (n < 16) {
            CHECK(status == TAPE_TRUNCATED);
            continue;
        }
        CHECK(status == TAPE_OK);
        CHECK(tape_data_next(&r, &chunk) == (n == 16 ? TAPE_EOF : TAPE_TRUNCATED));
        tape_data_reader_close(&r);
    }
    s.data = buffer;
    s.size = size - 1;
    s.pos = 0;
    CHECK(tape_data_read_stream(&meta, read_one, &s, sizeof buffer, &r) == TAPE_OK);
    CHECK(tape_data_next(&r, &chunk) == TAPE_TRUNCATED);
    tape_data_reader_close(&r);
    if (topic != 7) {
        memset(buffer + 48, 0, size - 48);
        CHECK(tape_data_read_buffer(&meta, (tape_bytes){buffer, size}, sizeof buffer, &r) == TAPE_OK);
        CHECK(tape_data_next(&r, &chunk) == TAPE_INVALID);
        tape_data_reader_close(&r);
    }
}

// Independent literal-only blocks verify codec selection even when the
// compressed representation is larger than the original message.
static void compressed_fixtures(void) {
    const uint8_t lz4[] = {0xf0, 12};
    const uint8_t zstd[] = {0x28, 0xb5, 0x2f, 0xfd, 0x20, 27, 0xd9, 0, 0};
    const tape_bytes prefixes[] = {{lz4, sizeof lz4}, {zstd, sizeof zstd}};
    const uint8_t body[] = {
        105,0,0,0,0,0,0,0, 90,0,0,0,0,0,0,0, 3,0,0,0,0,0,0,0, 1,0,2,
    };
    tape_meta meta = metadata();
    for (size_t i = 0; i < 2; ++i) {
        uint8_t bytes[96] = {};
        memcpy(bytes, uuid.bytes, 16);
        bytes[16] = (uint8_t)topics[i + 1].id;
        bytes[24] = 1;
        bytes[32] = (uint8_t)(prefixes[i].size + sizeof body);
        bytes[40] = sizeof body;
        memcpy(bytes + 48, prefixes[i].data, prefixes[i].size);
        memcpy(bytes + 48 + prefixes[i].size, body, sizeof body);
        tape_bytes buffer = {bytes, 48 + bytes[32]};
        tape_data_reader r;
        tape_chunk chunk;
        CHECK(tape_data_read_buffer(&meta, buffer, sizeof bytes, &r) == TAPE_OK);
        CHECK(tape_data_next(&r, &chunk) == TAPE_OK);
        CHECK(chunk.body.size == sizeof body && !memcmp(chunk.body.data, body, sizeof body));
        CHECK(tape_data_next(&r, &chunk) == TAPE_EOF);
        tape_data_reader_close(&r);
    }
}

static void mixed_recording(void) {
    tape_meta original = metadata();
    uint8_t metadata_bytes[512], index_bytes[272], bytes[16384];
    size_t written;
    CHECK(tape_meta_write_buffer(&original, metadata_bytes, sizeof metadata_bytes, &written) == TAPE_OK);
    const tape_meta *meta;
    CHECK(tape_meta_read_buffer((tape_bytes){metadata_bytes, written}, &meta) == TAPE_OK);
    tape_data_writer w;
    CHECK(tape_data_write_buffer(meta, bytes, sizeof bytes, &w) == TAPE_OK);
    tape_chunk_descriptor entries[4];
    const tape_topic_id ids[] = {8, 7, 9, 8};
    for (size_t i = 0; i < 4; ++i)
        CHECK(tape_data_append_chunk(&w, ids[i], messages, 3, &entries[i]) == TAPE_OK);
    tape_bytes data = {bytes, w.offset};
    tape_data_writer_close(&w);
    tape_index index = {meta->uuid, entries, 4};
    CHECK(tape_index_write_buffer(&index, index_bytes, sizeof index_bytes, &written) == TAPE_OK);
    tape_index_reader ir;
    CHECK(tape_index_read_buffer((tape_bytes){index_bytes, written}, &ir) == TAPE_OK);
    tape_data_reader r;
    CHECK(tape_data_read_buffer(meta, data, sizeof bytes, &r) == TAPE_OK);
    tape_chunk chunk;
    for (size_t i = 0; i < 4; ++i) {
        tape_chunk_descriptor entry;
        CHECK(tape_index_next(&ir, &entry) == TAPE_OK);
        CHECK(tape_data_next(&r, &chunk) == TAPE_OK);
        check_chunk(chunk, entry);
        CHECK(chunk.descriptor.topic_id == ids[i]);
        if (ids[i] == 7) CHECK(chunk.body.data == bytes + entry.offset + 32);
    }
    for (size_t i = 4; i > 0; --i) {
        CHECK(tape_data_read_indexed(&r, &entries[i - 1], &chunk) == TAPE_OK);
        check_chunk(chunk, entries[i - 1]);
    }
    tape_chunk_descriptor bad = entries[0];
    bad.length++;
    CHECK(tape_data_read_indexed(&r, &bad, &chunk) == TAPE_INVALID);
    bad = entries[1];
    bad.source.min++;
    CHECK(tape_data_read_indexed(&r, &bad, &chunk) == TAPE_INVALID);
    tape_data_reader_close(&r);
    tape_meta_free(meta);
}

static void invalid_data(void) {
    tape_meta meta = metadata();
    tape_data_writer w;
    uint8_t bytes[256];
    tape_chunk_descriptor entry;
    CHECK(tape_data_write_buffer(&meta, bytes, sizeof bytes, &w) == TAPE_OK);
    CHECK(tape_data_append_chunk(&w, 6, messages, 1, &entry) == TAPE_INVALID);
    CHECK(tape_data_append_chunk(&w, 7, messages, 0, &entry) == TAPE_INVALID);
    tape_message invalid = {.payload = {payload, SIZE_MAX}};
    CHECK(tape_data_append_chunk(&w, 7, &invalid, 1, &entry) == TAPE_OVERFLOW);
    CHECK(w.offset == 16);
    CHECK(tape_data_append_chunk(&w, 7, messages + 2, 1, &entry) == TAPE_OK);
    tape_bytes data = {bytes, w.offset};
    tape_data_writer_close(&w);

    tape_data_reader r;
    tape_chunk chunk;
    bytes[0] ^= 1;
    CHECK(tape_data_read_buffer(&meta, data, 256, &r) == TAPE_INVALID);
    bytes[0] ^= 1;
    CHECK(tape_data_read_buffer(&meta, data, 26, &r) == TAPE_OK);
    CHECK(tape_data_next(&r, &chunk) == TAPE_NO_SPACE);
    tape_data_reader_close(&r);
    // Unknown topic, reserved bits, count, stored size, raw size, payload size.
    const size_t fields[] = {16, 20, 24, 32, 40, 64};
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        bytes[fields[i]] ^= 1;
        CHECK(tape_data_read_buffer(&meta, data, 256, &r) == TAPE_OK);
        CHECK(tape_data_next(&r, &chunk) == TAPE_INVALID);
        tape_data_reader_close(&r);
        bytes[fields[i]] ^= 1;
    }
    stream s = {bytes, 50, 0};
    CHECK(tape_data_write_stream(&meta, write_two, &s, &w) == TAPE_OK);
    CHECK(tape_data_append_chunk(&w, 7, messages, 1, &entry) == TAPE_IO_ERROR);
    CHECK(w.offset == 16);
    tape_data_writer_close(&w);
    CHECK(tape_data_read_stream(&meta, fail_read, nullptr, 256, &r) == TAPE_IO_ERROR);
}

int main(void) {
    wire_format();
    round_trip(7);
    round_trip(8);
    round_trip(9);
    compressed_fixtures();
    mixed_recording();
    invalid_data();
    return 0;
}
