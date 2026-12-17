#include "core/tape.h"

#include "core/tests/test_helpers.h"

static tape_sink sink(stream *s) {
    return (tape_sink){write_two, s, nullptr};
}

static tape_bytes view(stream s) {
    return (tape_bytes){s.data, s.pos};
}

static void recording(void) {
    uint8_t m[1024], i[512], d[2048];
    stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
    tape_writer *w;
    tape_writer_options options = {1024, 2, 2};
    CHECK(tape_writer_open(uuid, sink(&meta), sink(&index), sink(&data), options, &w) == TAPE_OK);
    tape_topic_id a, b;
    tape_type_descriptor type = {.name = {"T", 1}};
    CHECK(tape_writer_add_topic(w, (tape_string_view){"a", 1}, &type, TAPE_COMPRESSION_LZ4, &a) == TAPE_OK);
    CHECK(tape_writer_add_topic(w, (tape_string_view){"b", 1}, &type, TAPE_COMPRESSION_NONE, &b) == TAPE_OK);
    uint8_t byte = 42;
    for (uint64_t t = 4; t; --t) {
        tape_message message = {t, 9 - t, {&byte, 1}};
        CHECK(tape_writer_write(w, a, message) == TAPE_OK);
        byte++;
    }
    CHECK(index.pos == 16 + 120);
    tape_reader *r;
    CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) == TAPE_OK);
    CHECK(!tape_reader_finished(r));
    const tape_meta *snapshot = tape_reader_meta(r);
    CHECK(snapshot->type_count == 1 && snapshot->index_segment_count == 1);
    CHECK(snapshot->index_segments[0].offset == 16 && snapshot->index_segments[0].length == 120);
    CHECK(snapshot->index_segments[0].publish.min == 1 && snapshot->index_segments[0].publish.max == 4);
    tape_query *q;
    CHECK(tape_reader_query(r, &a, 1, TAPE_SOURCE_TIME, (tape_time_range){6, 7}, &q) == TAPE_OK);
    tape_message msg;
    tape_topic_id topic;
    CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && topic == a && msg.payload.data[0] == 43);
    CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && msg.publish_ts == 2);
    CHECK(tape_query_next(q, &topic, &msg) == TAPE_EOF);
    tape_query_close(q);
    tape_reader_close(r);
    CHECK(tape_writer_write(w, b, (tape_message){0, 0, {}}) == TAPE_OK);
    CHECK(tape_writer_close(w) == TAPE_OK);
    CHECK(index.pos == 16 + 4 * 60);
    const uint8_t stop[60] = {};
    CHECK(memcmp(i + index.pos - sizeof stop, stop, sizeof stop) == 0);
    CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) == TAPE_OK);
    CHECK(tape_reader_finished(r));
    CHECK(tape_reader_query(r, &b, 1, TAPE_PUBLISH_TIME, (tape_time_range){0, 0}, &q) == TAPE_OK);
    CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && topic == b);
    CHECK(tape_query_next(q, &topic, &msg) == TAPE_EOF);
    tape_query_close(q);
    tape_reader_close(r);
    // Move the last descriptor past 4 GiB without allocating the gap.
    uint8_t *last = i + 16 + 2 * TAPE_INDEX_ENTRY_SIZE;
    tape_chunk_descriptor entry;
    CHECK(tape_index_decode_entry((tape_bytes){last, TAPE_INDEX_ENTRY_SIZE}, &entry) == TAPE_OK);
    tape_bytes bytes = {d + entry.offset, (size_t)entry.length};
    entry.offset = (UINT64_C(1) << 33) + 17;
    CHECK(tape_index_encode_entry(&entry, last, TAPE_INDEX_ENTRY_SIZE) == TAPE_OK);
    CHECK(tape_reader_open(view(meta), view(index), (tape_bytes){d, 16}, 1024, &r) == TAPE_OK);
    CHECK(tape_reader_query(r, &b, 1, TAPE_PUBLISH_TIME, (tape_time_range){0, 0}, &q) == TAPE_OK);
    uint64_t offset;
    size_t length;
    CHECK(tape_query_range(q, &offset, &length) == TAPE_OK);
    CHECK(offset == entry.offset && length == bytes.size);
    CHECK(tape_query_supply(q, bytes) == TAPE_OK);
    CHECK(tape_query_range(q, &offset, &length) == TAPE_INVALID);
    CHECK(tape_query_message(q, &topic, &msg) == TAPE_OK && topic == b);
    CHECK(tape_query_message(q, &topic, &msg) == TAPE_EOF);
    CHECK(tape_query_range(q, &offset, &length) == TAPE_EOF);
    tape_query_close(q);
    tape_reader_close(r);
    i[0] ^= 1;
    CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) == TAPE_INVALID);
}

static void interrupted(void) {
    uint8_t m[256], i[256], d[32];
    stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
    tape_writer *w;
    CHECK(tape_writer_open(uuid, sink(&meta), sink(&index), sink(&data),
                           (tape_writer_options){1024, 0, 1}, &w) == TAPE_OK);
    tape_type_descriptor type = {.name = {"T", 1}};
    tape_topic_id id;
    CHECK(tape_writer_add_topic(w, (tape_string_view){"t", 1}, &type, TAPE_COMPRESSION_NONE, &id) == TAPE_OK);
    CHECK(tape_writer_write(w, id, (tape_message){}) == TAPE_OK);
    CHECK(tape_writer_close(w) == TAPE_IO_ERROR);
    CHECK(index.pos == 16);
    tape_reader *r;
    CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) == TAPE_OK);
    CHECK(!tape_reader_finished(r));
    tape_reader_close(r);
}

static void stop_token(void) {
    uint8_t bytes[77];
    memcpy(bytes, uuid.bytes, 16);
    stream s = {bytes, sizeof bytes, 16};
    CHECK(tape_index_append_stop(write_two, &s) == TAPE_OK && s.pos == 76);
    s.pos = 0;
    tape_index_reader reader;
    tape_chunk_descriptor entry;
    CHECK(tape_index_read_stream(read_one, &s, &reader) == TAPE_OK);
    CHECK(tape_index_next(&reader, &entry) == TAPE_STOP);
    CHECK(tape_index_next(&reader, &entry) == TAPE_STOP && s.pos == 76);
    CHECK(tape_index_read_buffer((tape_bytes){bytes, 77}, &reader) == TAPE_OK);
    CHECK(tape_index_next(&reader, &entry) == TAPE_INVALID);
    for (size_t n = 17; n < 76; ++n) {
        CHECK(tape_index_read_buffer((tape_bytes){bytes, n}, &reader) == TAPE_OK);
        CHECK(tape_index_next_prefix(&reader, &entry) == TAPE_EOF);
    }
    bytes[75] ^= 1;
    CHECK(tape_index_read_buffer((tape_bytes){bytes, 76}, &reader) == TAPE_OK);
    CHECK(tape_index_next(&reader, &entry) == TAPE_INVALID);
    CHECK(tape_index_read_stream(fail_read, nullptr, &reader) == TAPE_IO_ERROR);
}

int main(void) {
    recording();
    interrupted();
    stop_token();
    return 0;
}
