#include "core/index.h"
#include "core/index_file.h"

#include "core/tests/test_helpers.h"

static const tape_chunk_descriptor chunks[] = {
    {7, 16, 512, {100, 119}, {80, 110}, 20},
    {8, 528, 8192, {115, 115}, {0, UINT64_MAX}, 1},
    {7, 8720, 512, {120, 139}, {95, 125}, 20},
};

static void same_chunk(tape_chunk_descriptor a, tape_chunk_descriptor b) {
    CHECK(a.topic_id == b.topic_id && a.offset == b.offset && a.length == b.length);
    CHECK(a.publish.min == b.publish.min && a.publish.max == b.publish.max);
    CHECK(a.source.min == b.source.min && a.source.max == b.source.max);
    CHECK(a.message_count == b.message_count);
}

static void wire_format(void) {
    // Independent fixture for chunk A, including CRC-32C 0x02c9db66.
    const uint8_t expected[] = {
        7,0,0,0, 16,0,0,0,0,0,0,0, 0,2,0,0,0,0,0,0,
        100,0,0,0,0,0,0,0, 119,0,0,0,0,0,0,0,
        80,0,0,0,0,0,0,0, 110,0,0,0,0,0,0,0,
        20,0,0,0,0,0,0,0, 0x66,0xdb,0xc9,0x02,
    };
    uint8_t bytes[64];
    CHECK(sizeof expected == TAPE_INDEX_ENTRY_SIZE);
    CHECK(tape_index_encode_entry(chunks, bytes, 63) == TAPE_NO_SPACE);
    CHECK(tape_index_encode_entry(chunks, bytes, 64) == TAPE_OK);
    CHECK(memcmp(bytes, expected, sizeof expected) == 0);
    tape_chunk_descriptor out;
    CHECK(tape_index_decode_entry((tape_bytes){bytes, 64}, &out) == TAPE_OK);
    same_chunk(out, chunks[0]);
    for (size_t i = 0; i < sizeof bytes; ++i) {
        bytes[i] ^= 1;
        CHECK(tape_index_decode_entry((tape_bytes){bytes, 64}, &out) == TAPE_CHECKSUM_ERROR);
        bytes[i] ^= 1;
    }
    tape_chunk_descriptor large = {
        UINT32_MAX, 1ULL << 40, 1ULL << 32, {10, UINT64_MAX}, {0, 0}, 1ULL << 35,
    };
    CHECK(tape_index_encode_entry(&large, bytes, 64) == TAPE_OK);
    CHECK(tape_index_decode_entry((tape_bytes){bytes, 64}, &out) == TAPE_OK);
    same_chunk(out, large);
}

static void check_reader(tape_index_reader *reader, stream *s) {
    CHECK(memcmp(reader->uuid.bytes, uuid.bytes, 16) == 0);
    if (s) CHECK(s->pos == 16);
    tape_chunk_descriptor out;
    for (size_t i = 0; i < 3; ++i) {
        CHECK(tape_index_next(reader, &out) == TAPE_OK);
        same_chunk(out, chunks[i]);
        if (s) CHECK(s->pos == 16 + 64 * (i + 1));
    }
    CHECK(tape_index_next(reader, &out) == TAPE_EOF);
    CHECK(tape_index_next(reader, &out) == TAPE_EOF);
}

static void round_trip(void) {
    const tape_index index = {uuid, chunks, 3};
    size_t size, written;
    CHECK(tape_index_encoded_size(&index, &size) == TAPE_OK && size == 208);
    uint8_t storage[209], streamed[208];
    uint8_t *bytes = storage + 1;
    memset(bytes, 0xaa, size);
    CHECK(tape_index_write_buffer(&index, bytes, size - 1, &written) == TAPE_NO_SPACE);
    CHECK(written == 0);
    for (size_t i = 0; i < size; ++i) CHECK(bytes[i] == 0xaa);
    CHECK(tape_index_write_buffer(&index, bytes, size, &written) == TAPE_OK && written == size);
    tape_index_reader reader;
    CHECK(tape_index_read_buffer((tape_bytes){bytes, size}, &reader) == TAPE_OK);
    check_reader(&reader, nullptr);
    tape_chunk_descriptor out;
    CHECK(tape_index_decode_entry((tape_bytes){bytes + 144, 64}, &out) == TAPE_OK);
    same_chunk(out, chunks[2]);

    stream s = {streamed, size, 0};
    CHECK(tape_index_write_stream(&index, write_two, &s) == TAPE_OK);
    CHECK(s.pos == size && memcmp(bytes, streamed, size) == 0);
    CHECK(tape_index_append_entry(chunks, write_two, &s) == TAPE_IO_ERROR);
    s.pos = 0;
    CHECK(tape_index_read_stream(read_one, &s, &reader) == TAPE_OK);
    check_reader(&reader, &s);

    FILE *file = tmpfile();
    CHECK(file);
    const tape_index header = {.uuid = uuid};
    CHECK(tape_index_write_file(&header, file) == TAPE_OK);
    for (size_t i = 0; i < 3; ++i)
        CHECK(tape_index_append_entry_file(&chunks[i], file) == TAPE_OK);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    CHECK(tape_index_read_file(file, &reader) == TAPE_OK);
    check_reader(&reader, nullptr);
    CHECK(fseek(file, 144, SEEK_SET) == 0);
    CHECK(tape_index_read_entry_file(file, &out) == TAPE_OK);
    same_chunk(out, chunks[2]);
    CHECK(tape_index_read_entry_file(file, &out) == TAPE_EOF);
    CHECK(fclose(file) == 0);
}

static void timelines(void) {
    const tape_time_range point = {100, 100};
    for (size_t i = 0; i < 3; ++i) {
        CHECK(tape_index_matches(&chunks[i], 7, TAPE_PUBLISH_TIME, point) == (i == 0));
        CHECK(tape_index_matches(&chunks[i], 7, TAPE_SOURCE_TIME, point) == (i != 1));
    }
    CHECK(tape_index_matches(&chunks[1], 8, TAPE_SOURCE_TIME, point));
    const tape_time_range boundary = {119, 120};
    CHECK(tape_index_matches(&chunks[0], 7, TAPE_PUBLISH_TIME, boundary));
    CHECK(tape_index_matches(&chunks[2], 7, TAPE_PUBLISH_TIME, boundary));
}

static void check_tail(uint8_t *bytes, size_t size, size_t count,
                       tape_status strict, tape_status prefix) {
    for (unsigned mode = 0; mode < 4; ++mode) {
        tape_index_reader reader;
        stream s = {bytes, size, 0};
        tape_status status = mode & 1 ? tape_index_read_stream(read_one, &s, &reader)
            : tape_index_read_buffer((tape_bytes){bytes, size}, &reader);
        if (size < 16) {
            CHECK(status == TAPE_TRUNCATED);
            continue;
        }
        CHECK(status == TAPE_OK);
        tape_chunk_descriptor out;
        for (size_t i = 0; i <= count; ++i) {
            status = mode & 2 ? tape_index_next_prefix(&reader, &out)
                              : tape_index_next(&reader, &out);
            if (i == count) CHECK(status == (mode & 2 ? prefix : strict));
            else {
                CHECK(status == TAPE_OK);
                same_chunk(out, chunks[i]);
            }
        }
    }
}

static void interrupted_write(void) {
    uint8_t bytes[208];
    size_t size;
    tape_index index = {uuid, chunks, 3};
    CHECK(tape_index_write_buffer(&index, bytes, sizeof bytes, &size) == TAPE_OK);
    for (size_t n = 0; n <= size; ++n) {
        size_t payload = n < 16 ? 0 : n - 16;
        check_tail(bytes, n, payload / 64, payload % 64 ? TAPE_TRUNCATED : TAPE_EOF, TAPE_EOF);
    }
    bytes[207] ^= 1;
    check_tail(bytes, size, 2, TAPE_CHECKSUM_ERROR, TAPE_EOF);
    bytes[80] ^= 1;
    check_tail(bytes, size, 1, TAPE_CHECKSUM_ERROR, TAPE_CHECKSUM_ERROR);
    CHECK(tape_index_encode_entry(chunks, bytes + 80, 64) == TAPE_OK);
    check_tail(bytes, size, 1, TAPE_INVALID, TAPE_INVALID);
}

static void invalid_input(void) {
    tape_index_reader reader;
    CHECK(tape_index_read_stream(fail_read, nullptr, &reader) == TAPE_IO_ERROR);
    CHECK(tape_index_read_file(nullptr, &reader) == TAPE_INVALID);
    uint8_t bytes[208] = {};
    CHECK(tape_index_read_buffer((tape_bytes){bytes, sizeof bytes}, &reader) == TAPE_INVALID);
    tape_chunk_descriptor bad[] = {chunks[0], chunks[0]};
    tape_index index = {uuid, bad, 2};
    stream s = {bytes, sizeof bytes, 0};
    CHECK(tape_index_write_stream(&index, write_two, &s) == TAPE_INVALID);
    CHECK(s.pos == 0);
    size_t size;
    index.entry_count = SIZE_MAX;
    CHECK(tape_index_encoded_size(&index, &size) == TAPE_OVERFLOW);
    bad[0].offset = UINT64_MAX;
    CHECK(tape_index_append_entry(bad, write_two, &s) == TAPE_INVALID);
    bad[0].offset = 15;
    CHECK(tape_index_append_entry(bad, write_two, &s) == TAPE_INVALID);
    bad[0] = chunks[0];
    bad[0].publish.min = 120;
    CHECK(tape_index_append_entry(bad, write_two, &s) == TAPE_INVALID);
    bad[0] = chunks[0];
    bad[0].length = 0;
    CHECK(tape_index_append_entry(bad, write_two, &s) == TAPE_INVALID);
    CHECK(s.pos == 0);
}

int main(void) {
    wire_format();
    round_trip();
    timelines();
    interrupted_write();
    invalid_input();
    return 0;
}
