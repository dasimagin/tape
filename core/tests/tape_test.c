#include "core/src/index.h"
#include "core/src/meta.h"
#include <tape/tape.h>

#include "core/tests/test_helpers.h"

static tape_sink sink(stream *s) { return (tape_sink){s, write_two, nullptr}; }

static tape_bytes_view view(stream s) {
  return (tape_bytes_view){s.data, s.pos};
}

static void uuid_header(void) {
  // RFC 9562, Appendix A.6.
  tape_uuid id = {{
      0x01,
      0x7f,
      0x22,
      0xe2,
      0x79,
      0xb0,
      0x7c,
      0xc3,
      0x98,
      0xc4,
      0xdc,
      0x0c,
      0x0c,
      0x07,
      0x39,
      0x8f,
  }};
  uint64_t ms;
  CHECK(tape_uuid_is_valid(id));
  CHECK(tape_uuid_timestamp_ms(id, &ms) == TAPE_OK && ms == 1645557742000ULL);
  CHECK(tape_uuid_timestamp_ms(id, nullptr) == TAPE_INVALID);
  id.bytes[8] = 0x7f;
  CHECK(!tape_uuid_is_valid(id));
  id.bytes[8] = 0xc0;
  CHECK(!tape_uuid_is_valid(id));
  id.bytes[8] = 0xe0;
  CHECK(!tape_uuid_is_valid(id) &&
        tape_uuid_timestamp_ms(id, &ms) == TAPE_INVALID);

  tape_uuid v4 = uuid;
  v4.bytes[6] = 0x4c;
  CHECK(!tape_uuid_is_valid(v4));
  CHECK(tape_uuid_timestamp_ms(v4, &ms) == TAPE_INVALID &&
        ms == 1645557742000ULL);
  tape_bytes_view header = {v4.bytes, sizeof v4.bytes};
  tape_reader *r;
  CHECK(tape_reader_open(header, header, header, 1024, &r) == TAPE_INVALID);
  tape_uuid other = uuid;
  other.bytes[15] ^= 1;
  header = (tape_bytes_view){other.bytes, sizeof other.bytes};
  CHECK(tape_reader_open(header, header, header, 1024, &r) == TAPE_OK);
  CHECK(tape_reader_topics(r).size == 0);
  CHECK(tape_reader_types(r).size == 0);
  tape_reader_close(r);
  CHECK(tape_reader_open(header, header, (tape_bytes_view){uuid.bytes, 16},
                         1024, &r) == TAPE_INVALID);
  stream output = {};
  tape_writer *w;
  CHECK(tape_writer_open(v4, sink(&output), sink(&output), sink(&output),
                         (tape_writer_options){.chunk.bytes = 1024},
                         &w) == TAPE_INVALID);

  tape_uuid a, b;
  CHECK(tape_uuid_generate(nullptr) == TAPE_INVALID);
  CHECK(tape_uuid_generate(&a) == TAPE_OK && tape_uuid_is_valid(a));
  CHECK(tape_uuid_generate(&b) == TAPE_OK && tape_uuid_is_valid(b));
  CHECK(memcmp(a.bytes, b.bytes, sizeof a.bytes) != 0);
}

static tape_type_id add_test_type(tape_writer *w) {
  tape_type_id type;
  CHECK(tape_writer_add_type(w, (tape_string_view){"T", 1},
                             (tape_string_view){}, (tape_bytes_view){},
                             &type) == TAPE_OK);
  return type;
}

static void shared_type(void) {
  uint8_t m[512], i[128], d[32];
  stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0},
         data = {d, sizeof d, 0};
  tape_writer *w;
  CHECK(tape_writer_open(uuid, sink(&meta), sink(&index), sink(&data),
                         (tape_writer_options){.chunk.bytes = 1024},
                         &w) == TAPE_OK);
  tape_topic_id topic;
  CHECK(tape_writer_add_topic(w, (tape_string_view){"a", 1}, 0,
                              TAPE_COMPRESSION_NONE, &topic) == TAPE_INVALID);
  uint8_t bytes[] = {1, 0, 2};
  tape_string_view name = {"robot.Imu", 9};
  tape_string_view encoding = {"fbs", 3};
  tape_type_id type, again = UINT32_MAX;
  CHECK(tape_writer_add_type(w, name, encoding, (tape_bytes_view){bytes, 3},
                             &type) == TAPE_OK);
  bytes[0] = 0;
  const uint8_t original[] = {1, 0, 2};
  CHECK(tape_writer_add_type(w, name, encoding, (tape_bytes_view){original, 3},
                             &again) == TAPE_ALREADY_EXISTS);
  CHECK(again == type);
  for (char c = 'a'; c <= 'e'; ++c) {
    CHECK(tape_writer_add_topic(w, (tape_string_view){&c, 1}, type,
                                TAPE_COMPRESSION_NONE, &topic) == TAPE_OK);
  }
  CHECK(tape_writer_close(w) == TAPE_OK);
  tape_reader *r;
  CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) ==
        TAPE_OK);
  tape_type_view types = tape_reader_types(r);
  tape_topic_view topics = tape_reader_topics(r);
  CHECK(types.size == 1 && types.data[0].id == type);
  CHECK(types.data[0].schema.size == sizeof original &&
        !memcmp(types.data[0].schema.data, original, sizeof original));
  CHECK(topics.size == 5);
  for (size_t j = 0; j < topics.size; ++j) {
    CHECK(topics.data[j].type_id == type);
  }
  tape_reader_close(r);
}

static void recording(void) {
  uint8_t m[1024], i[512], d[2048];
  stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0},
         data = {d, sizeof d, 0};
  tape_writer *w;
  tape_writer_options options = {.chunk = {.bytes = 1024, .count = 2},
                                 .segment.count = 2};
  CHECK(tape_writer_open(uuid, sink(&meta), sink(&index), sink(&data), options,
                         &w) == TAPE_OK);
  tape_topic_id a, b;
  tape_type_id type = add_test_type(w);
  CHECK(tape_writer_add_topic(w, (tape_string_view){"a", 1}, type,
                              TAPE_COMPRESSION_LZ4, &a) == TAPE_OK);
  CHECK(tape_writer_add_topic(w, (tape_string_view){"b", 1}, type,
                              TAPE_COMPRESSION_NONE, &b) == TAPE_OK);
  uint8_t byte = 42;
  for (uint64_t t = 4; t; --t) {
    tape_message message = {t, 9 - t, {&byte, 1}};
    CHECK(tape_writer_write(w, a, message) == TAPE_OK);
    byte++;
  }
  CHECK(index.pos == 16 + 120);
  tape_reader *r;
  CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) ==
        TAPE_OK);
  CHECK(!tape_reader_finished(r));
  const tape_meta *snapshot;
  CHECK(tape_meta_read_buffer(view(meta), &snapshot) == TAPE_OK);
  tape_uuid id = tape_reader_uuid(r);
  CHECK(!memcmp(id.bytes, uuid.bytes, sizeof id.bytes));
  tape_topic_view topics = tape_reader_topics(r);
  tape_type_view types = tape_reader_types(r);
  CHECK(topics.size == 2 && types.size == 1);
  CHECK(topics.data[0].id == a && topics.data[1].id == b);
  CHECK(topics.data[0].type_id == types.data[0].id);
  CHECK(types.data[0].encoding.size == 3 &&
        !memcmp(types.data[0].encoding.data, "raw", 3));
  CHECK(snapshot->index_segment_count == 1);
  CHECK(snapshot->index_segments[0].offset == 16 &&
        snapshot->index_segments[0].length == 120);
  CHECK(snapshot->index_segments[0].publish.min == 1 &&
        snapshot->index_segments[0].publish.max == 4);
  tape_meta_free(snapshot);
  tape_query *q;
  CHECK(tape_reader_query(r, &a, 1, TAPE_SOURCE_TIME, (tape_time_range){6, 7},
                          &q) == TAPE_OK);
  tape_message msg;
  tape_topic_id topic;
  CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && topic == a &&
        msg.payload.data[0] == 43);
  CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && msg.publish_ts == 2);
  CHECK(tape_query_next(q, &topic, &msg) == TAPE_EOF);
  tape_query_close(q);
  CHECK(tape_reader_topics(r).data == topics.data);
  CHECK(tape_reader_types(r).data == types.data);
  tape_reader_close(r);
  CHECK(tape_writer_write(w, b, (tape_message){0, 0, {}}) == TAPE_OK);
  CHECK(tape_writer_close(w) == TAPE_OK);
  CHECK(index.pos == 16 + 4 * 60);
  const uint8_t stop[60] = {};
  CHECK(memcmp(i + index.pos - sizeof stop, stop, sizeof stop) == 0);
  CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) ==
        TAPE_OK);
  CHECK(tape_reader_finished(r));
  CHECK(tape_reader_query(r, &b, 1, TAPE_PUBLISH_TIME, (tape_time_range){0, 0},
                          &q) == TAPE_OK);
  CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && topic == b);
  CHECK(tape_query_next(q, &topic, &msg) == TAPE_EOF);
  tape_query_close(q);
  tape_reader_close(r);
  // Move the last descriptor past 4 GiB without allocating the gap.
  uint8_t *last = i + 16 + 2 * TAPE_INDEX_ENTRY_SIZE;
  tape_chunk_descriptor entry;
  CHECK(tape_index_decode_entry((tape_bytes_view){last, TAPE_INDEX_ENTRY_SIZE},
                                &entry) == TAPE_OK);
  tape_bytes_view bytes = {d + entry.offset, (size_t)entry.length};
  entry.offset = (UINT64_C(1) << 33) + 17;
  CHECK(tape_index_encode_entry(&entry, last, TAPE_INDEX_ENTRY_SIZE) ==
        TAPE_OK);
  CHECK(tape_reader_open(view(meta), view(index), (tape_bytes_view){d, 16},
                         1024, &r) == TAPE_OK);
  CHECK(tape_reader_query(r, &b, 1, TAPE_PUBLISH_TIME, (tape_time_range){0, 0},
                          &q) == TAPE_OK);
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
  CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) ==
        TAPE_INVALID);
}

static void segment_coverage(void) {
  uint8_t m[1024], i[512], d[1024];
  stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0},
         data = {d, sizeof d, 0};
  tape_writer *w;
  CHECK(tape_writer_open(
            uuid, sink(&meta), sink(&index), sink(&data),
            (tape_writer_options){.chunk = {.bytes = 1024, .count = 1},
                                  .segment.count = 2},
            &w) == TAPE_OK);
  tape_type_id type = add_test_type(w);
  tape_topic_id a, b;
  CHECK(tape_writer_add_topic(w, (tape_string_view){"a", 1}, type,
                              TAPE_COMPRESSION_NONE, &a) == TAPE_OK);
  CHECK(tape_writer_add_topic(w, (tape_string_view){"b", 1}, type,
                              TAPE_COMPRESSION_NONE, &b) == TAPE_OK);
  size_t descriptors = meta.pos;
  // Two interrupted runs, a full segment and a tail with an earlier timestamp.
  tape_topic_id ids[] = {a, b, a, a, a};
  for (size_t j = 0; j < 5; ++j) {
    CHECK(tape_writer_write(w, ids[j], (tape_message){5 - j, j, {}}) ==
          TAPE_OK);
  }
  tape_reader *r;
  CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) ==
        TAPE_OK);
  const tape_meta *snapshot;
  CHECK(tape_meta_read_buffer(view(meta), &snapshot) == TAPE_OK);
  CHECK(snapshot->index_segment_count == 3);
  const tape_index_segment *segments = snapshot->index_segments;
  CHECK(segments[0].topic_id == a && segments[0].length == 60);
  CHECK(segments[1].topic_id == b && segments[1].length == 60);
  CHECK(segments[2].topic_id == a && segments[2].length == 120);

  // Omit B's segment. A's prefix is complete, but a combined query needs B.
  uint8_t buf[1024];
  stream partial = {buf, sizeof buf, descriptors};
  memcpy(buf, m, descriptors);
  CHECK(tape_meta_append_segment(&segments[0], write_two, &partial) == TAPE_OK);
  CHECK(tape_meta_append_segment(&segments[2], write_two, &partial) == TAPE_OK);
  tape_meta_free(snapshot);
  tape_reader_close(r);
  CHECK(tape_reader_open(view(partial), view(index), view(data), 1024, &r) ==
        TAPE_OK);
  tape_query *q;
  tape_topic_id topic;
  tape_message msg;
  tape_time_range all = {0, UINT64_MAX};
  CHECK(tape_reader_query(r, ids, 2, TAPE_PUBLISH_TIME, all, &q) == TAPE_OK);
  for (size_t j = 0; j < 5; ++j) {
    CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && topic == ids[j] &&
          msg.source_ts == j);
  }
  CHECK(tape_query_next(q, &topic, &msg) == TAPE_EOF);
  tape_query_close(q);
  tape_reader_close(r);

  // A filtered query must not even decode the gap. Invalidate B's offset.
  memset(i + 16 + TAPE_INDEX_ENTRY_SIZE + 4, 0, 8);
  CHECK(tape_reader_open(view(partial), view(index), view(data), 1024, &r) ==
        TAPE_OK);
  CHECK(tape_reader_query(r, &a, 1, TAPE_PUBLISH_TIME, (tape_time_range){1, 3},
                          &q) == TAPE_OK);
  for (uint64_t t = 3; t; --t) {
    CHECK(tape_query_next(q, &topic, &msg) == TAPE_OK && topic == a &&
          msg.publish_ts == t);
  }
  CHECK(tape_query_next(q, &topic, &msg) == TAPE_EOF);
  tape_query_close(q);
  tape_reader_close(r);

  CHECK(tape_writer_close(w) == TAPE_OK);
}

static void block_limits(void) {
  uint8_t m[1024], i[512], d[1024];
  stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0},
         data = {d, sizeof d, 0};
  tape_writer *w;
  CHECK(tape_writer_open(uuid, sink(&meta), sink(&index), sink(&data),
                         (tape_writer_options){}, &w) == TAPE_INVALID);
  tape_writer_options options = {
      .chunk = {.bytes = 1024, .duration_ns = 5},
      .segment = {.duration_ns = 10},
  };
  CHECK(tape_writer_open(uuid, sink(&meta), sink(&index), sink(&data), options,
                         &w) == TAPE_OK);
  tape_type_id type = add_test_type(w);
  tape_topic_id id;
  CHECK(tape_writer_add_topic(w, (tape_string_view){"t", 1}, type,
                              TAPE_COMPRESSION_NONE, &id) == TAPE_OK);
  const uint64_t times[] = {10, 5, 12, 15, 1, 2, UINT64_MAX};
  const size_t chunks[] = {0, 1, 1, 1, 2, 2, 3};
  for (size_t j = 0; j < sizeof times / sizeof times[0]; ++j) {
    tape_message msg = {times[j], j % 2 ? UINT64_MAX : 0, {}};
    CHECK(tape_writer_write(w, id, msg) == TAPE_OK);
    CHECK(index.pos == 16 + chunks[j] * TAPE_INDEX_ENTRY_SIZE);
  }
  CHECK(tape_writer_close(w) == TAPE_OK);
  const tape_meta *snapshot;
  CHECK(tape_meta_read_buffer(view(meta), &snapshot) == TAPE_OK);
  CHECK(snapshot->index_segment_count == 3);
  const tape_index_segment *segments = snapshot->index_segments;
  CHECK(segments[0].length == 2 * TAPE_INDEX_ENTRY_SIZE);
  CHECK(segments[0].publish.min == 5 && segments[0].publish.max == 15);
  CHECK(segments[0].source.min == 0 && segments[0].source.max == UINT64_MAX);
  CHECK(segments[1].publish.min == 1 && segments[1].publish.max == 2);
  CHECK(segments[2].publish.min == UINT64_MAX);
  tape_meta_free(snapshot);
}

static void segment_limits(void) {
  const tape_block_limits limits[] = {
      {},
      {.bytes = 1},
      {.bytes = 125},
      {.bytes = 180, .count = 1},
      {.duration_ns = 1},
  };
  const size_t expected[] = {0, 3, 2, 3, 3};
  for (size_t j = 0; j < sizeof limits / sizeof limits[0]; ++j) {
    uint8_t m[512], i[256], d[512];
    stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0},
           data = {d, sizeof d, 0};
    tape_writer_options options = {.chunk.bytes = 48, .segment = limits[j]};
    tape_writer *w;
    CHECK(tape_writer_open(uuid, sink(&meta), sink(&index), sink(&data),
                           options, &w) == TAPE_OK);
    tape_type_id type = add_test_type(w);
    tape_topic_id id;
    CHECK(tape_writer_add_topic(w, (tape_string_view){"t", 1}, type,
                                TAPE_COMPRESSION_NONE, &id) == TAPE_OK);
    for (uint64_t t = 0; t < 6; t += 2) {
      CHECK(tape_writer_write(w, id, (tape_message){t, 0, {}}) == TAPE_OK);
    }
    uint8_t payload[32] = {};
    tape_message large = {9, 0, {payload, sizeof payload}};
    CHECK(tape_writer_write(w, id, large) == TAPE_OK);
    CHECK(index.pos == 16 + 3 * TAPE_INDEX_ENTRY_SIZE);
    CHECK(tape_writer_close(w) == TAPE_OK);
    const tape_meta *snapshot;
    CHECK(tape_meta_read_buffer(view(meta), &snapshot) == TAPE_OK);
    CHECK(snapshot->index_segment_count == expected[j]);
    tape_meta_free(snapshot);
  }
}

static void interrupted(void) {
  uint8_t m[256], i[256], d[32];
  stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0},
         data = {d, sizeof d, 0};
  tape_writer *w;
  CHECK(tape_writer_open(
            uuid, sink(&meta), sink(&index), sink(&data),
            (tape_writer_options){.chunk.bytes = 1024, .segment.count = 1},
            &w) == TAPE_OK);
  tape_type_id type = add_test_type(w);
  tape_topic_id id;
  CHECK(tape_writer_add_topic(w, (tape_string_view){"t", 1}, type,
                              TAPE_COMPRESSION_NONE, &id) == TAPE_OK);
  CHECK(tape_writer_write(w, id, (tape_message){}) == TAPE_OK);
  CHECK(tape_writer_close(w) == TAPE_IO_ERROR);
  CHECK(index.pos == 16);
  tape_reader *r;
  CHECK(tape_reader_open(view(meta), view(index), view(data), 1024, &r) ==
        TAPE_OK);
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
  CHECK(tape_index_read_buffer((tape_bytes_view){bytes, 77}, &reader) ==
        TAPE_OK);
  CHECK(tape_index_next(&reader, &entry) == TAPE_INVALID);
  for (size_t n = 17; n < 76; ++n) {
    CHECK(tape_index_read_buffer((tape_bytes_view){bytes, n}, &reader) ==
          TAPE_OK);
    CHECK(tape_index_next_prefix(&reader, &entry) == TAPE_EOF);
  }
  bytes[75] ^= 1;
  CHECK(tape_index_read_buffer((tape_bytes_view){bytes, 76}, &reader) ==
        TAPE_OK);
  CHECK(tape_index_next(&reader, &entry) == TAPE_INVALID);
  CHECK(tape_index_read_stream(fail_read, nullptr, &reader) == TAPE_IO_ERROR);
}

int main(void) {
  uuid_header();
  shared_type();
  recording();
  segment_coverage();
  block_limits();
  segment_limits();
  interrupted();
  stop_token();
  return 0;
}
