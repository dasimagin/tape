#include "core/src/index.h"
#include "core/src/meta.h"
#include <tape/core.h>

#include "core/tests/test_helpers.h"

static tape_sink sink(Stream* const meta, Stream* const index, Stream* const data) {
  return tape_sink{
      .meta = {meta, writeTwo, nullptr},
      .index = {index, writeTwo, nullptr},
      .data = {data, writeTwo, nullptr},
  };
}

static tape_bytes_view view(const Stream s) { return tape_bytes_view{s.data, s.pos}; }

static size_t readBytes(
    void* const context,
    const uint64_t offset,
    uint8_t* const data,
    const size_t size) {
  memcpy(data, static_cast<const uint8_t*>(context) + offset, size);
  return size;
}

static tape_input input(const tape_bytes_view bytes) {
  return {const_cast<uint8_t*>(bytes.data), readBytes, bytes.size};
}

static tape_status openReader(
    const tape_bytes_view meta,
    const tape_bytes_view index,
    const tape_bytes_view data,
    tape_reader** const out) {
  const tape_source source = {input(meta), input(index), input(data)};
  return tape_reader_open(&source, nullptr, out);
}

TEST(Tape, UuidHeader) {
  // RFC 9562, Appendix A.6.
  tape_uuid id = {
      {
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
      },
  };
  uint64_t ms;
  ASSERT_TRUE(tape_uuid_is_valid(id));
  ASSERT_EQ(tape_uuid_timestamp_ms(id, &ms), TAPE_OK);
  ASSERT_EQ(ms, 1645557742000ULL);
  ASSERT_EQ(tape_uuid_timestamp_ms(id, nullptr), TAPE_INVALID);
  id.bytes[8] = 0x7f;
  ASSERT_FALSE(tape_uuid_is_valid(id));
  id.bytes[8] = 0xc0;
  ASSERT_FALSE(tape_uuid_is_valid(id));
  id.bytes[8] = 0xe0;
  ASSERT_FALSE(tape_uuid_is_valid(id));
  ASSERT_EQ(tape_uuid_timestamp_ms(id, &ms), TAPE_INVALID);

  tape_uuid v4 = uuid;
  v4.bytes[6] = 0x4c;
  ASSERT_FALSE(tape_uuid_is_valid(v4));
  ASSERT_EQ(tape_uuid_timestamp_ms(v4, &ms), TAPE_INVALID);
  ASSERT_EQ(ms, 1645557742000ULL);
  tape_bytes_view header = {v4.bytes, sizeof v4.bytes};
  tape_reader* r;
  ASSERT_EQ(openReader(header, header, header, &r), TAPE_CORRUPTED);
  tape_uuid other = uuid;
  other.bytes[15] ^= 1;
  header = tape_bytes_view{other.bytes, sizeof other.bytes};
  ASSERT_EQ(openReader(header, header, header, &r), TAPE_OK);
  ASSERT_EQ(tape_reader_topics(r).size, 0u);
  ASSERT_EQ(tape_reader_types(r).size, 0u);
  tape_reader_close(r);
  ASSERT_EQ(
      openReader(header, header, tape_bytes_view{uuid.bytes, 16}, &r),
      TAPE_CORRUPTED);
  Stream output = {};
  const tape_sink outputs = sink(&output, &output, &output);
  tape_writer* w;
  ASSERT_EQ(tape_writer_open(v4, &outputs, nullptr, &w), TAPE_INVALID);

  tape_uuid a, b;
  ASSERT_EQ(tape_uuid_generate(nullptr), TAPE_INVALID);
  ASSERT_EQ(tape_uuid_generate(&a), TAPE_OK);
  ASSERT_TRUE(tape_uuid_is_valid(a));
  ASSERT_EQ(tape_uuid_generate(&b), TAPE_OK);
  ASSERT_TRUE(tape_uuid_is_valid(b));
  ASSERT_NE(memcmp(a.bytes, b.bytes, sizeof a.bytes), 0);
}

static void addTestType(tape_writer* const w, tape_type_id* const type) {
  ASSERT_EQ(
      tape_writer_add_type(
          w,
          tape_string_view{"T", 1},
          tape_string_view{},
          tape_bytes_view{},
          type),
      TAPE_OK);
}

TEST(Tape, WriterOptions) {
  uint8_t m[256], i[256], d[256];
  Stream meta = {m, sizeof m}, index = {i, sizeof i}, data = {d, sizeof d};
  tape_sink outputs = sink(&meta, &index, &data);
  tape_writer* w;
  ASSERT_EQ(tape_writer_open(uuid, nullptr, nullptr, &w), TAPE_INVALID);
  ASSERT_EQ(w, nullptr);

  tape_writer_options options = {.chunk = {1024, 1, 0}, .segment = {}};
  ASSERT_EQ(tape_writer_open(uuid, &outputs, &options, &w), TAPE_OK);
  outputs = {};
  options.chunk.count = 0;
  tape_type_id type;
  ASSERT_NO_FATAL_FAILURE(addTestType(w, &type));
  tape_topic_id topic;
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"t", 1}, type, TAPE_COMPRESSION_NONE, &topic),
      TAPE_OK);
  ASSERT_EQ(tape_writer_write(w, topic, tape_message{}), TAPE_OK);
  ASSERT_EQ(index.pos, sizeof(tape_uuid) + TAPE_INDEX_ENTRY_SIZE);
  ASSERT_EQ(tape_writer_close(w), TAPE_OK);
}

TEST(Tape, SharedType) {
  uint8_t m[512], i[128], d[32];
  Stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
  tape_writer* w;
  const tape_sink outputs = sink(&meta, &index, &data);
  ASSERT_EQ(tape_writer_open(uuid, &outputs, nullptr, &w), TAPE_OK);
  tape_topic_id topic;
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"a", 1}, 0, TAPE_COMPRESSION_NONE, &topic),
      TAPE_INVALID);
  uint8_t bytes[] = {1, 0, 2};
  const tape_string_view name = {"robot.Imu", 9};
  const tape_string_view encoding = {"fbs", 3};
  tape_type_id type, again = UINT32_MAX;
  ASSERT_EQ(tape_writer_add_type(w, name, encoding, tape_bytes_view{bytes, 3}, &type), TAPE_OK);
  bytes[0] = 0;
  const uint8_t original[] = {1, 0, 2};
  ASSERT_EQ(
      tape_writer_add_type(w, name, encoding, tape_bytes_view{original, 3}, &again),
      TAPE_ALREADY_EXISTS);
  ASSERT_EQ(again, type);
  for (char c = 'a'; c <= 'e'; ++c) {
    ASSERT_EQ(
        tape_writer_add_topic(w, tape_string_view{&c, 1}, type, TAPE_COMPRESSION_NONE, &topic),
        TAPE_OK);
  }
  tape_topic_id existing = UINT32_MAX;
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"e", 1}, type, TAPE_COMPRESSION_LZ4, &existing),
      TAPE_ALREADY_EXISTS);
  ASSERT_EQ(existing, topic);
  ASSERT_EQ(tape_writer_close(w), TAPE_OK);
  tape_reader* r;
  ASSERT_EQ(openReader(view(meta), view(index), view(data), &r), TAPE_OK);
  const tape_type_view types = tape_reader_types(r);
  const tape_topic_view topics = tape_reader_topics(r);
  ASSERT_EQ(types.size, 1u);
  ASSERT_EQ(types.data[0].id, type);
  ASSERT_EQ(types.data[0].schema.size, sizeof original);
  ASSERT_EQ(memcmp(types.data[0].schema.data, original, sizeof original), 0);
  ASSERT_EQ(topics.size, 5u);
  ASSERT_EQ(topics.data[4].compression, TAPE_COMPRESSION_NONE);
  for (size_t j = 0; j < topics.size; ++j) {
    ASSERT_EQ(topics.data[j].type_id, type);
  }
  tape_reader_close(r);
}

TEST(Tape, Recording) {
  uint8_t m[1024], i[512], d[2048];
  Stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
  tape_writer* w;
  const tape_writer_options options = {.chunk = {1024, 2, 0}, .segment = {0, 2, 0}};
  const tape_sink outputs = sink(&meta, &index, &data);
  ASSERT_EQ(tape_writer_open(uuid, &outputs, &options, &w), TAPE_OK);
  tape_topic_id a, b;
  tape_type_id type;
  ASSERT_NO_FATAL_FAILURE(addTestType(w, &type));
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"a", 1}, type, TAPE_COMPRESSION_LZ4, &a),
      TAPE_OK);
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"b", 1}, type, TAPE_COMPRESSION_NONE, &b),
      TAPE_OK);
  uint8_t byte = 42;
  for (uint64_t t = 4; t; --t) {
    const tape_message message = {t, 9 - t, {&byte, 1}};
    ASSERT_EQ(tape_writer_write(w, a, message), TAPE_OK);
    byte++;
  }
  ASSERT_EQ(index.pos, 16u + 120);
  ASSERT_EQ(tape_writer_write(w, b, tape_message{0, 0, {}}), TAPE_OK);
  ASSERT_EQ(tape_writer_close(w), TAPE_OK);
  ASSERT_EQ(index.pos, sizeof(tape_uuid) + 3 * TAPE_INDEX_ENTRY_SIZE);
  tape_reader* r;
  ASSERT_EQ(openReader(view(meta), view(index), view(data), &r), TAPE_OK);
  const tape_meta* snapshot;
  ASSERT_EQ(tape_meta_read_buffer(view(meta), &snapshot), TAPE_OK);
  const tape_uuid id = tape_reader_uuid(r);
  ASSERT_EQ(memcmp(id.bytes, uuid.bytes, sizeof id.bytes), 0);
  const tape_topic_view topics = tape_reader_topics(r);
  const tape_type_view types = tape_reader_types(r);
  ASSERT_EQ(topics.size, 2u);
  ASSERT_EQ(types.size, 1u);
  ASSERT_EQ(topics.data[0].id, a);
  ASSERT_EQ(topics.data[1].id, b);
  ASSERT_EQ(topics.data[0].type_id, types.data[0].id);
  ASSERT_EQ(types.data[0].encoding.size, 3u);
  ASSERT_EQ(memcmp(types.data[0].encoding.data, "raw", 3), 0);
  ASSERT_EQ(snapshot->index_segment_count, 2u);
  ASSERT_EQ(snapshot->index_segments[0].offset, 16u);
  ASSERT_EQ(snapshot->index_segments[0].length, 120u);
  ASSERT_EQ(snapshot->index_segments[0].publish.min, 1u);
  ASSERT_EQ(snapshot->index_segments[0].publish.max, 4u);
  tape_meta_free(snapshot);
  tape_query* q;
  ASSERT_EQ(tape_reader_query(r, &a, 1, TAPE_SOURCE_TIME, tape_time_range{6, 7}, &q), TAPE_OK);
  tape_message msg;
  tape_topic_id topic;
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_OK);
  ASSERT_EQ(topic, a);
  ASSERT_EQ(msg.payload.data[0], 43u);
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_OK);
  ASSERT_EQ(msg.publish_ts, 2u);
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_EOF);
  tape_query_close(q);
  ASSERT_EQ(tape_reader_topics(r).data, topics.data);
  ASSERT_EQ(tape_reader_types(r).data, types.data);
  ASSERT_EQ(tape_reader_query(r, &b, 1, TAPE_PUBLISH_TIME, tape_time_range{0, 0}, &q), TAPE_OK);
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_OK);
  ASSERT_EQ(topic, b);
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_EOF);
  tape_query_close(q);
  tape_reader_close(r);
  i[0] ^= 1;
  ASSERT_EQ(openReader(view(meta), view(index), view(data), &r), TAPE_CORRUPTED);
}

TEST(Tape, SegmentCoverage) {
  uint8_t m[1024], i[512], d[1024];
  Stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
  tape_writer* w;
  const tape_sink outputs = sink(&meta, &index, &data);
  const tape_writer_options options = {.chunk = {1024, 1, 0}, .segment = {0, 2, 0}};
  ASSERT_EQ(tape_writer_open(uuid, &outputs, &options, &w), TAPE_OK);
  tape_type_id type;
  ASSERT_NO_FATAL_FAILURE(addTestType(w, &type));
  tape_topic_id a, b;
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"a", 1}, type, TAPE_COMPRESSION_NONE, &a),
      TAPE_OK);
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"b", 1}, type, TAPE_COMPRESSION_NONE, &b),
      TAPE_OK);
  const size_t descriptors = meta.pos;
  // Two interrupted runs, a full segment and a tail with an earlier timestamp.
  const tape_topic_id ids[] = {a, b, a, a, a};
  for (size_t j = 0; j < 5; ++j) {
    ASSERT_EQ(tape_writer_write(w, ids[j], tape_message{5 - j, j, {}}), TAPE_OK);
  }
  tape_reader* r;
  ASSERT_EQ(openReader(view(meta), view(index), view(data), &r), TAPE_OK);
  const tape_meta* snapshot;
  ASSERT_EQ(tape_meta_read_buffer(view(meta), &snapshot), TAPE_OK);
  ASSERT_EQ(snapshot->index_segment_count, 3u);
  const tape_index_segment* const segments = snapshot->index_segments;
  ASSERT_EQ(segments[0].topic_id, a);
  ASSERT_EQ(segments[0].length, 60u);
  ASSERT_EQ(segments[1].topic_id, b);
  ASSERT_EQ(segments[1].length, 60u);
  ASSERT_EQ(segments[2].topic_id, a);
  ASSERT_EQ(segments[2].length, 120u);

  // Omit B's segment. A's prefix is complete, but a combined query needs B.
  uint8_t buf[1024];
  Stream partial = {buf, sizeof buf, descriptors};
  memcpy(buf, m, descriptors);
  ASSERT_EQ(tape_meta_append_segment(&segments[0], writeTwo, &partial), TAPE_OK);
  ASSERT_EQ(tape_meta_append_segment(&segments[2], writeTwo, &partial), TAPE_OK);
  tape_meta_free(snapshot);
  tape_reader_close(r);
  ASSERT_EQ(openReader(view(partial), view(index), view(data), &r), TAPE_OK);
  tape_query* q;
  tape_topic_id topic;
  tape_message msg;
  const tape_time_range all = {0, UINT64_MAX};
  ASSERT_EQ(tape_reader_query(r, ids, 2, TAPE_PUBLISH_TIME, all, &q), TAPE_OK);
  for (size_t j = 0; j < 5; ++j) {
    ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_OK);
    ASSERT_EQ(topic, ids[j]);
    ASSERT_EQ(msg.source_ts, j);
  }
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_EOF);
  tape_query_close(q);
  tape_reader_close(r);

  // A filtered query must not even decode the gap. Invalidate B's offset.
  memset(i + 16 + TAPE_INDEX_ENTRY_SIZE + 4, 0, 8);
  ASSERT_EQ(openReader(view(partial), view(index), view(data), &r), TAPE_OK);
  ASSERT_EQ(tape_reader_query(r, &a, 1, TAPE_PUBLISH_TIME, tape_time_range{1, 3}, &q), TAPE_OK);
  for (uint64_t t = 3; t; --t) {
    ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_OK);
    ASSERT_EQ(topic, a);
    ASSERT_EQ(msg.publish_ts, t);
  }
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_EOF);
  tape_query_close(q);
  tape_reader_close(r);

  ASSERT_EQ(tape_writer_close(w), TAPE_OK);
}

TEST(Tape, BlockLimits) {
  uint8_t m[1024], i[512], d[1024];
  Stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
  tape_writer* w;
  const tape_sink outputs = sink(&meta, &index, &data);
  const tape_writer_options invalid = {};
  ASSERT_EQ(tape_writer_open(uuid, &outputs, &invalid, &w), TAPE_INVALID);
  const tape_writer_options options = {
      .chunk = {1024, 0, 5},
      .segment = {0, 0, 10},
  };
  ASSERT_EQ(tape_writer_open(uuid, &outputs, &options, &w), TAPE_OK);
  tape_type_id type;
  ASSERT_NO_FATAL_FAILURE(addTestType(w, &type));
  tape_topic_id id;
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"t", 1}, type, TAPE_COMPRESSION_NONE, &id),
      TAPE_OK);
  const uint64_t times[] = {10, 5, 12, 15, 1, 2, UINT64_MAX};
  const size_t chunks[] = {0, 1, 1, 1, 2, 2, 3};
  for (size_t j = 0; j < sizeof times / sizeof times[0]; ++j) {
    const tape_message msg = {times[j], j % 2 ? UINT64_MAX : 0, {}};
    ASSERT_EQ(tape_writer_write(w, id, msg), TAPE_OK);
    ASSERT_EQ(index.pos, 16u + chunks[j] * TAPE_INDEX_ENTRY_SIZE);
  }
  ASSERT_EQ(tape_writer_close(w), TAPE_OK);
  const tape_meta* snapshot;
  ASSERT_EQ(tape_meta_read_buffer(view(meta), &snapshot), TAPE_OK);
  ASSERT_EQ(snapshot->index_segment_count, 3u);
  const tape_index_segment* const segments = snapshot->index_segments;
  ASSERT_EQ(segments[0].length, 2u * TAPE_INDEX_ENTRY_SIZE);
  ASSERT_EQ(segments[0].publish.min, 5u);
  ASSERT_EQ(segments[0].publish.max, 15u);
  ASSERT_EQ(segments[0].source.min, 0u);
  ASSERT_EQ(segments[0].source.max, UINT64_MAX);
  ASSERT_EQ(segments[1].publish.min, 1u);
  ASSERT_EQ(segments[1].publish.max, 2u);
  ASSERT_EQ(segments[2].publish.min, UINT64_MAX);
  tape_meta_free(snapshot);
}

TEST(Tape, SegmentLimits) {
  const tape_block_limits limits[] = {
      {},
      {1, 0, 0},
      {125, 0, 0},
      {180, 1, 0},
      {0, 0, 1},
  };
  const size_t expected[] = {0, 3, 2, 3, 3};
  for (size_t j = 0; j < sizeof limits / sizeof limits[0]; ++j) {
    uint8_t m[512], i[256], d[512];
    Stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
    const tape_writer_options options = {.chunk = {48, 0, 0}, .segment = limits[j]};
    tape_writer* w;
    const tape_sink outputs = sink(&meta, &index, &data);
    ASSERT_EQ(tape_writer_open(uuid, &outputs, &options, &w), TAPE_OK);
    tape_type_id type;
    ASSERT_NO_FATAL_FAILURE(addTestType(w, &type));
    tape_topic_id id;
    ASSERT_EQ(
        tape_writer_add_topic(w, tape_string_view{"t", 1}, type, TAPE_COMPRESSION_NONE, &id),
        TAPE_OK);
    for (uint64_t t = 0; t < 6; t += 2) {
      ASSERT_EQ(tape_writer_write(w, id, tape_message{t, 0, {}}), TAPE_OK);
    }
    const uint8_t payload[32] = {};
    const tape_message large = {9, 0, {payload, sizeof payload}};
    ASSERT_EQ(tape_writer_write(w, id, large), TAPE_OK);
    ASSERT_EQ(index.pos, 16u + 3 * TAPE_INDEX_ENTRY_SIZE);
    ASSERT_EQ(tape_writer_close(w), TAPE_OK);
    const tape_meta* snapshot;
    ASSERT_EQ(tape_meta_read_buffer(view(meta), &snapshot), TAPE_OK);
    ASSERT_EQ(snapshot->index_segment_count, expected[j]);
    tape_meta_free(snapshot);
  }
}

TEST(Tape, Interrupted) {
  uint8_t m[256], i[256], d[32];
  Stream meta = {m, sizeof m, 0}, index = {i, sizeof i, 0}, data = {d, sizeof d, 0};
  tape_writer* w;
  const tape_sink outputs = sink(&meta, &index, &data);
  const tape_writer_options options = {.chunk = {1024, 0, 0}, .segment = {0, 1, 0}};
  ASSERT_EQ(tape_writer_open(uuid, &outputs, &options, &w), TAPE_OK);
  tape_type_id type;
  ASSERT_NO_FATAL_FAILURE(addTestType(w, &type));
  tape_topic_id id;
  ASSERT_EQ(
      tape_writer_add_topic(w, tape_string_view{"t", 1}, type, TAPE_COMPRESSION_NONE, &id),
      TAPE_OK);
  ASSERT_EQ(tape_writer_write(w, id, tape_message{}), TAPE_OK);
  ASSERT_EQ(tape_writer_close(w), TAPE_IO_ERROR);
  ASSERT_EQ(index.pos, 16u);
}

TEST(Tape, IndexBoundaries) {
  uint8_t bytes[sizeof(tape_uuid) + TAPE_INDEX_ENTRY_SIZE] = {};
  memcpy(bytes, uuid.bytes, sizeof uuid.bytes);
  const tape_bytes_view header = {bytes, sizeof(tape_uuid)};
  tape_reader* r;
  for (size_t n = sizeof(tape_uuid) + 1; n < sizeof bytes; ++n) {
    ASSERT_EQ(openReader(header, {bytes, n}, header, &r), TAPE_CORRUPTED);
    ASSERT_EQ(r, nullptr);
  }
  ASSERT_EQ(openReader(header, {bytes, sizeof bytes}, header, &r), TAPE_OK);
  tape_query* q;
  ASSERT_EQ(tape_reader_query(r, nullptr, 0, TAPE_PUBLISH_TIME, {0, UINT64_MAX}, &q), TAPE_OK);
  tape_topic_id topic;
  tape_message message;
  ASSERT_EQ(tape_query_next(q, &topic, &message), TAPE_CORRUPTED);
  tape_query_close(q);
  tape_reader_close(r);
}

TEST(Tape, ReaderInputErrors) {
  const tape_input header = input({uuid.bytes, sizeof uuid.bytes});
  tape_source source = {header, header, header};
  tape_reader* r;
  ASSERT_EQ(tape_reader_open(nullptr, nullptr, &r), TAPE_INVALID);
  ASSERT_EQ(tape_reader_open(&source, nullptr, nullptr), TAPE_INVALID);
  source.data.read = nullptr;
  ASSERT_EQ(tape_reader_open(&source, nullptr, &r), TAPE_INVALID);
  source.data.read = [](void*, uint64_t, uint8_t*, size_t) -> size_t { return 0; };
  ASSERT_EQ(tape_reader_open(&source, nullptr, &r), TAPE_CORRUPTED);
  source.data.read = [](void*, uint64_t, uint8_t*, size_t) { return SIZE_MAX; };
  ASSERT_EQ(tape_reader_open(&source, nullptr, &r), TAPE_IO_ERROR);
  source.data.read = [](void*, uint64_t, uint8_t*, size_t n) { return n + 1; };
  ASSERT_EQ(tape_reader_open(&source, nullptr, &r), TAPE_IO_ERROR);
  ASSERT_EQ(r, nullptr);
}

TEST(Tape, IndexBlocks) {
  constexpr size_t count = 600;
  uint8_t bytes[sizeof(tape_uuid) + count * TAPE_INDEX_ENTRY_SIZE];
  memcpy(bytes, uuid.bytes, sizeof uuid.bytes);
  for (size_t j = 0; j < count; ++j) {
    const tape_chunk_descriptor entry = {1, 16 + 64 * j, 64, {j, j}, {j, j}, 1};
    uint8_t* const p = bytes + sizeof(tape_uuid) + j * TAPE_INDEX_ENTRY_SIZE;
    ASSERT_EQ(tape_index_encode_entry(&entry, p, TAPE_INDEX_ENTRY_SIZE), TAPE_OK);
  }
  const auto read = [](void* const ctx, const uint64_t offset, uint8_t* const dst, const size_t n) {
    EXPECT_LT(n, count * TAPE_INDEX_ENTRY_SIZE);
    return readBytes(ctx, offset, dst, n);
  };
  const tape_input header = input({uuid.bytes, sizeof uuid.bytes});
  uint64_t last = 0;
  const auto readData = [](void* const ctx, const uint64_t offset, uint8_t* const dst, const size_t n) {
    if (!offset && n == sizeof(tape_uuid)) {
      memcpy(dst, uuid.bytes, n);
      return n;
    }
    *static_cast<uint64_t*>(ctx) = offset;
    return SIZE_MAX;
  };
  const tape_source source = {header, {bytes, read, sizeof bytes}, {&last, readData, 16 + 64 * count}};
  tape_reader* r;
  ASSERT_EQ(tape_reader_open(&source, nullptr, &r), TAPE_OK);
  tape_query* q;
  ASSERT_EQ(tape_reader_query(r, nullptr, 0, TAPE_PUBLISH_TIME, {count - 1, count - 1}, &q), TAPE_OK);
  tape_topic_id topic;
  tape_message message;
  ASSERT_EQ(tape_query_next(q, &topic, &message), TAPE_IO_ERROR);
  ASSERT_EQ(last, 16 + 64 * (count - 1));
  ASSERT_EQ(tape_query_next(q, &topic, &message), TAPE_IO_ERROR);
  tape_query_close(q);
  tape_reader_close(r);
}

// Only the file header and a distant tail are readable. Force short reads.
struct SparseInput {
  const uint8_t* bytes;
  uint64_t offset;
  size_t length;
  size_t copied = 0;

  static size_t read(void* const context, const uint64_t pos, uint8_t* const dst, const size_t size) {
    auto& file = *static_cast<SparseInput*>(context);
    const size_t header = sizeof(tape_uuid);
    const uint8_t* src;
    if (pos < header && size <= header - pos) {
      src = file.bytes + pos;
    } else if (pos >= file.offset && pos <= file.offset + file.length &&
               size <= file.offset + file.length - pos) {
      src = file.bytes + header + (pos - file.offset);
    } else {
      return SIZE_MAX;
    }
    const size_t n = size < 5 ? size : 5;
    memcpy(dst, src, n);
    file.copied += n;
    return n;
  }

  tape_input source() { return {this, read, offset + length}; }
};

TEST(Tape, SparseSource) {
  uint8_t m[256], i[128], d[128];
  Stream meta = {m, sizeof m}, index = {i, sizeof i}, data = {d, sizeof d};
  const tape_sink outputs = sink(&meta, &index, &data);
  const tape_writer_options options = {.chunk = {1024, 0, 0}, .segment = {}};
  tape_writer* w;
  ASSERT_EQ(tape_writer_open(uuid, &outputs, &options, &w), TAPE_OK);
  tape_type_id type;
  ASSERT_NO_FATAL_FAILURE(addTestType(w, &type));
  tape_topic_id id;
  ASSERT_EQ(tape_writer_add_topic(w, {"t", 1}, type, TAPE_COMPRESSION_NONE, &id), TAPE_OK);
  ASSERT_EQ(tape_writer_write(w, id, {1, 1, {}}), TAPE_OK);
  ASSERT_EQ(tape_writer_close(w), TAPE_OK);

  // Skip 100 million entries and read the final chunk beyond 4 GiB.
  const uint64_t gap = UINT64_C(100000000) * TAPE_INDEX_ENTRY_SIZE;
  const tape_index_segment segment = {id, sizeof(tape_uuid), gap, {0, 0}, {0, 0}};
  ASSERT_EQ(tape_meta_append_segment(&segment, writeTwo, &meta), TAPE_OK);
  SparseInput ix{i, sizeof(tape_uuid) + gap, TAPE_INDEX_ENTRY_SIZE};
  SparseInput body{d, UINT64_C(1) << 33, data.pos - sizeof(tape_uuid)};
  const tape_chunk_descriptor entry = {id, body.offset, body.length, {1, 1}, {1, 1}, 1};
  ASSERT_EQ(tape_index_encode_entry(&entry, i + sizeof(tape_uuid), ix.length), TAPE_OK);
  tape_source source = {input(view(meta)), ix.source(), body.source()};
  tape_reader_options limits = {1024};
  tape_reader* r;
  ASSERT_EQ(tape_reader_open(&source, &limits, &r), TAPE_OK);
  source = {};
  limits = {};
  tape_query* q;
  ASSERT_EQ(tape_reader_query(r, &id, 1, TAPE_PUBLISH_TIME, {1, 1}, &q), TAPE_OK);
  ASSERT_EQ(ix.copied, sizeof(tape_uuid));
  ASSERT_EQ(body.copied, sizeof(tape_uuid));
  tape_topic_id topic;
  tape_message msg;
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_OK);
  ASSERT_EQ(topic, id);
  ASSERT_EQ(msg.publish_ts, 1u);
  ASSERT_EQ(tape_query_next(q, &topic, &msg), TAPE_EOF);
  ASSERT_EQ(ix.copied, index.pos);
  ASSERT_EQ(body.copied, data.pos);
  tape_query_close(q);
  tape_reader_close(r);
}
