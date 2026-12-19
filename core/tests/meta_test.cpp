#include "core/src/meta.h"
#include "core/src/meta_file.h"

#include "core/tests/test_helpers.h"

static_assert(sizeof(tape_compression) == 2);
static_assert(sizeof(tape_uuid) == 16);

static void sameBytes(const tape_bytes_view a, const tape_bytes_view b) {
  ASSERT_EQ(a.size, b.size);
  if (a.size) {
    ASSERT_EQ(memcmp(a.data, b.data, a.size), 0);
  } else {
    ASSERT_EQ(b.data, nullptr);
  }
}

static void sameString(const tape_string_view a, const tape_string_view b) {
  ASSERT_EQ(a.size, b.size);
  ASSERT_EQ(memcmp(a.data, b.data, a.size), 0);
}

static void sameMeta(const tape_meta* const expected, const tape_meta* const actual) {
  ASSERT_TRUE(actual);
  ASSERT_EQ(memcmp(expected->uuid.bytes, actual->uuid.bytes, 16), 0);
  ASSERT_EQ(actual->type_count, expected->type_count);
  ASSERT_EQ(actual->topic_count, expected->topic_count);
  ASSERT_EQ(actual->index_segment_count, expected->index_segment_count);
  for (size_t i = 0; i < actual->index_segment_count; ++i) {
    const tape_index_segment* const a = &expected->index_segments[i];
    const tape_index_segment* const b = &actual->index_segments[i];
    ASSERT_EQ(a->topic_id, b->topic_id);
    ASSERT_EQ(a->offset, b->offset);
    ASSERT_EQ(a->length, b->length);
    ASSERT_EQ(a->publish.min, b->publish.min);
    ASSERT_EQ(a->publish.max, b->publish.max);
    ASSERT_EQ(a->source.min, b->source.min);
    ASSERT_EQ(a->source.max, b->source.max);
  }
  for (size_t i = 0; i < actual->type_count; ++i) {
    const tape_type_descriptor* const a = &expected->types[i];
    const tape_type_descriptor* const b = &actual->types[i];
    ASSERT_EQ(a->id, b->id);
    sameString(a->encoding, b->encoding);
    sameString(a->name, b->name);
    sameBytes(a->schema, b->schema);
  }
  for (size_t i = 0; i < actual->topic_count; ++i) {
    const tape_topic_descriptor* const a = &expected->topics[i];
    const tape_topic_descriptor* const b = &actual->topics[i];
    ASSERT_EQ(a->id, b->id);
    ASSERT_EQ(a->type_id, b->type_id);
    ASSERT_EQ(a->compression, b->compression);
    sameString(a->name, b->name);
  }
}

TEST(Meta, RoundTrip) {
  uint8_t schema[9000] = {0x12, 0, 0xab};
  schema[8999] = 0xfe;
  const char imu[] = {'/', 'i', 'm', 'u'};
  const tape_type_descriptor types[] = {
      {5, {"robot.Imu", 9}, {"fbs", 3}, {schema, sizeof schema}},
      {22, {"image/jpeg", 10}, {"raw", 3}, {}},
      {300, {"robot.Pose", 10}, {"custom.pose", 11}, {}},
  };
  const tape_topic_descriptor topics[] = {
      {7, {imu, sizeof imu}, 5, TAPE_COMPRESSION_ZSTD},
      {500, {"/right", 6}, 22, TAPE_COMPRESSION_NONE},
      {8, {"/left", 5}, 22, TAPE_COMPRESSION_LZ4},
      {0, {"/pose", 5}, 300, TAPE_COMPRESSION_NONE},
  };
  const tape_index_segment segments[] = {
      {7, 16, 60, {100, 119}, {80, 110}},
      {500, 76, 60, {100, 115}, {0, UINT64_MAX}},
      {7, (1ULL << 33) + 44, 120, {120, 139}, {95, 125}},
  };
  const tape_meta original = {
      .uuid = uuid,
      .types = types,
      .type_count = sizeof types / sizeof types[0],
      .topics = topics,
      .topic_count = sizeof topics / sizeof topics[0],
      .index_segments = segments,
      .index_segment_count = 3,
  };
  size_t size, written;
  ASSERT_EQ(tape_meta_encoded_size(&original, &size), TAPE_OK);
  uint8_t* const bytes = static_cast<uint8_t*>(malloc(size));
  ASSERT_TRUE(bytes);
  memset(bytes, 0xaa, size);
  ASSERT_EQ(tape_meta_write_buffer(&original, bytes, size - 1, &written), TAPE_NO_SPACE);
  ASSERT_EQ(written, 0u);
  for (size_t i = 0; i < size; ++i) {
    ASSERT_EQ(bytes[i], 0xaa);
  }
  ASSERT_EQ(tape_meta_write_buffer(&original, bytes, size, &written), TAPE_OK);
  ASSERT_EQ(written, size);
  const tape_meta* decoded;
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, size}, &decoded), TAPE_OK);
  sameMeta(&original, decoded);
  ASSERT_EQ(decoded->types[0].encoding.data, (const char*)bytes + 29);
  ASSERT_EQ(decoded->types[0].name.data, (const char*)bytes + 36);
  ASSERT_EQ(decoded->types[0].schema.data, bytes + 49);
  tape_meta_free(decoded);

  Stream s = {.data = static_cast<uint8_t*>(malloc(size)), .size = size};
  ASSERT_TRUE(s.data);
  ASSERT_EQ(tape_meta_write_stream(&original, writeTwo, &s), TAPE_OK);
  ASSERT_EQ(s.pos, size);
  ASSERT_EQ(memcmp(s.data, bytes, size), 0);
  ASSERT_EQ(tape_meta_write_stream(&original, writeTwo, &s), TAPE_IO_ERROR);
  const tape_meta header = {uuid, nullptr, 0, nullptr, 0, nullptr, 0};
  s.pos = 0;
  memset(s.data, 0xaa, size);
  ASSERT_EQ(tape_meta_write_stream(&header, writeTwo, &s), TAPE_OK);
  for (size_t i = 0; i < original.type_count; ++i) {
    ASSERT_EQ(tape_meta_append_type(&types[i], writeTwo, &s), TAPE_OK);
  }
  for (size_t i = 0; i < original.topic_count; ++i) {
    ASSERT_EQ(tape_meta_append_topic(&topics[i], writeTwo, &s), TAPE_OK);
  }
  for (size_t i = 0; i < original.index_segment_count; ++i) {
    ASSERT_EQ(tape_meta_append_segment(&segments[i], writeTwo, &s), TAPE_OK);
  }
  ASSERT_EQ(s.pos, size);
  ASSERT_EQ(memcmp(s.data, bytes, size), 0);
  s.pos = 0;
  ASSERT_EQ(tape_meta_read_stream(readOne, &s, &decoded), TAPE_OK);
  free(s.data);
  sameMeta(&original, decoded);
  tape_meta_free(decoded);

  FILE* const file = tmpfile();
  ASSERT_TRUE(file);
  // Register a second type and its topics after publishing the first segment.
  ASSERT_EQ(tape_meta_write_file(&header, file), TAPE_OK);
  ASSERT_EQ(tape_meta_append_type_file(&types[0], file), TAPE_OK);
  ASSERT_EQ(tape_meta_append_topic_file(&topics[0], file), TAPE_OK);
  ASSERT_EQ(tape_meta_append_segment_file(&segments[0], file), TAPE_OK);
  for (size_t i = 1; i < original.type_count; ++i) {
    ASSERT_EQ(tape_meta_append_type_file(&types[i], file), TAPE_OK);
  }
  for (size_t i = 1; i < original.topic_count; ++i) {
    ASSERT_EQ(tape_meta_append_topic_file(&topics[i], file), TAPE_OK);
  }
  for (size_t i = 1; i < original.index_segment_count; ++i) {
    ASSERT_EQ(tape_meta_append_segment_file(&segments[i], file), TAPE_OK);
  }
  ASSERT_EQ(fseek(file, 0, SEEK_SET), 0);
  ASSERT_EQ(tape_meta_read_file(file, &decoded), TAPE_OK);
  ASSERT_EQ(fclose(file), 0);
  sameMeta(&original, decoded);
  tape_meta_free(decoded);
  free(bytes);
}

// Independent wire fixture, including the /imu example from the format page.
TEST(Meta, WireFormat) {
  uint8_t bytes[] = {
      0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0x7c, 0xde, 0x8f, 0x10, 0x32, 0x54, 0x76,
      0x98, 0xba, 0xdc, 1,    20,   0,    0,    0,    5,    0,    0,    0,    3,
      0,    0,    0,    'p',  'b',  'f',  1,    0,    0,    0,    'T',  0,    0,
      0,    0,    2,    18,   0,    0,    0,    7,    0,    0,    0,    5,    0,
      0,    0,    2,    0,    4,    0,    0,    0,    '/',  'i',  'm',  'u',
  };
  const tape_meta* meta;
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &meta), TAPE_OK);
  ASSERT_EQ(memcmp(meta->uuid.bytes, uuid.bytes, 16), 0);
  ASSERT_EQ(meta->type_count, 1u);
  ASSERT_EQ(meta->types[0].id, 5u);
  sameString(tape_string_view{"pbf", 3}, meta->types[0].encoding);
  ASSERT_EQ(meta->topic_count, 1u);
  ASSERT_EQ(meta->topics[0].id, 7u);
  ASSERT_EQ(meta->topics[0].type_id, 5u);
  ASSERT_EQ(meta->topics[0].compression, TAPE_COMPRESSION_ZSTD);
  sameString(tape_string_view{"/imu", 4}, meta->topics[0].name);
  uint8_t encoded[sizeof bytes];
  size_t written;
  ASSERT_EQ(tape_meta_write_buffer(meta, encoded, sizeof encoded, &written), TAPE_OK);
  ASSERT_EQ(written, sizeof bytes);
  ASSERT_EQ(memcmp(bytes, encoded, written), 0);

  // Forward references are resolved after the last record.
  memcpy(encoded + 16, bytes + 41, 23);
  memcpy(encoded + 39, bytes + 16, 25);
  const tape_meta* reordered;
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{encoded, sizeof encoded}, &reordered), TAPE_OK);
  sameMeta(meta, reordered);
  tape_meta_free(reordered);
  tape_meta_free(meta);

  for (size_t n = 0; n < sizeof bytes; ++n) {
    // A prefix ending at a record boundary is a valid shorter tape.
    const tape_status expected = (n == 16 || n == 41) ? TAPE_OK : TAPE_TRUNCATED;
    ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, n}, &meta), expected);
    ASSERT_EQ((meta != nullptr), (expected == TAPE_OK));
    tape_meta_free(meta);
    Stream s = {.data = bytes, .size = n};
    ASSERT_EQ(tape_meta_read_stream(readOne, &s, &meta), expected);
    ASSERT_EQ((meta != nullptr), (expected == TAPE_OK));
    tape_meta_free(meta);
  }
  ASSERT_EQ(tape_meta_read_stream(failRead, nullptr, &meta), TAPE_IO_ERROR);
  ASSERT_EQ(tape_meta_read_stream_prefix(failRead, nullptr, &meta), TAPE_IO_ERROR);
  ASSERT_EQ(tape_meta_read_buffer_prefix(tape_bytes_view{bytes, 5}, &meta), TAPE_TRUNCATED);
  ASSERT_FALSE(meta);
  bytes[50] = 9; // missing type
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &meta), TAPE_INVALID);
  bytes[50] = 5;
  bytes[55] = 1; // unknown compression with a valid low byte
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &meta), TAPE_INVALID);
  Stream invalid = {.data = bytes, .size = sizeof bytes};
  ASSERT_EQ(tape_meta_read_stream(readOne, &invalid, &meta), TAPE_INVALID);
  bytes[55] = 0;
  bytes[56] = 0xff; // name extends past the record
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &meta), TAPE_INVALID);
  bytes[56] = 4;
  bytes[25] = 0xff; // encoding extends past the record
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &meta), TAPE_INVALID);
  bytes[25] = 3;
  bytes[32] = 0xff; // type name extends past the record
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &meta), TAPE_INVALID);
  bytes[32] = 1;
  bytes[37] = 0xff; // schema extends past the record
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &meta), TAPE_INVALID);
}

TEST(Meta, FileHeader) {
  tape_meta meta = {uuid, nullptr, 0, nullptr, 0, nullptr, 0};
  uint8_t bytes[16];
  size_t size;
  ASSERT_EQ(tape_meta_write_buffer(&meta, bytes, sizeof bytes, &size), TAPE_OK);
  ASSERT_EQ(size, 16u);
  ASSERT_EQ(memcmp(bytes, uuid.bytes, 16), 0);
  const tape_meta* decoded;
  for (size_t n = 0; n < sizeof bytes; ++n) {
    Stream s = {.data = bytes, .size = n};
    ASSERT_EQ(tape_meta_read_stream_prefix(readOne, &s, &decoded), TAPE_TRUNCATED);
    ASSERT_FALSE(decoded);
    ASSERT_EQ(tape_meta_read_buffer_prefix(tape_bytes_view{bytes, n}, &decoded), TAPE_TRUNCATED);
    ASSERT_FALSE(decoded);
  }
  for (size_t i = 6; i <= 8; i += 2) {
    meta.uuid = uuid;
    meta.uuid.bytes[i] = 0;
    ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_INVALID);
    const tape_bytes_view bad = {meta.uuid.bytes, 16};
    ASSERT_EQ(tape_meta_read_buffer(bad, &decoded), TAPE_INVALID);
    Stream s = {.data = meta.uuid.bytes, .size = 16};
    ASSERT_EQ(tape_meta_read_stream_prefix(readOne, &s, &decoded), TAPE_INVALID);
  }
}

TEST(Meta, AppendErrors) {
  uint8_t bytes[32];
  Stream s = {.data = bytes, .size = sizeof bytes};
  tape_type_descriptor type = {.id = 0,
                               .name = {"T", 1},
                               .encoding = {"raw", 3},
                               .schema = {nullptr, 1}};
  tape_topic_descriptor topic = {};
  ASSERT_EQ(tape_meta_append_type(&type, writeTwo, &s), TAPE_INVALID);
  ASSERT_EQ(tape_meta_append_topic(&topic, writeTwo, &s), TAPE_INVALID);
  type.schema = tape_bytes_view{bytes, UINT32_MAX};
  topic.name = tape_string_view{"/imu", UINT32_MAX};
  ASSERT_EQ(tape_meta_append_type(&type, writeTwo, &s), TAPE_OVERFLOW);
  ASSERT_EQ(tape_meta_append_topic(&topic, writeTwo, &s), TAPE_OVERFLOW);
  ASSERT_EQ(s.pos, 0u);

  type.schema = tape_bytes_view{};
  type.encoding = tape_string_view{"x", UINT32_MAX};
  ASSERT_EQ(tape_meta_append_type(&type, writeTwo, &s), TAPE_OVERFLOW);
  type.encoding = tape_string_view{nullptr, 1};
  ASSERT_EQ(tape_meta_append_type(&type, writeTwo, &s), TAPE_INVALID);
  type.encoding = tape_string_view{"a\0b", 3};
  ASSERT_EQ(tape_meta_append_type(&type, writeTwo, &s), TAPE_INVALID);
  type.encoding = tape_string_view{"raw", 3};
  topic.name.size = 4;
  topic.compression = (tape_compression)3;
  ASSERT_EQ(tape_meta_append_topic(&topic, writeTwo, &s), TAPE_INVALID);
  ASSERT_EQ(s.pos, 0u);
  topic.compression = TAPE_COMPRESSION_NONE;
  ASSERT_EQ(tape_meta_append_type_file(&type, nullptr), TAPE_INVALID);
  ASSERT_EQ(tape_meta_append_topic_file(&topic, nullptr), TAPE_INVALID);
  s.size = 2;
  ASSERT_EQ(tape_meta_append_type(&type, writeTwo, &s), TAPE_IO_ERROR);
  s.pos = 0;
  ASSERT_EQ(tape_meta_append_topic(&topic, writeTwo, &s), TAPE_IO_ERROR);
}

TEST(Meta, InvalidDescriptors) {
  tape_type_descriptor types[] = {
      {.id = 1, .name = {"a", 1}, .encoding = {"raw", 3}, .schema = {}},
      {.id = 2, .name = {"b", 1}, .encoding = {"raw", 3}, .schema = {}},
  };
  tape_topic_descriptor topics[] = {
      {0, {"/a", 2}, 2, TAPE_COMPRESSION_NONE},
      {1, {"/b", 2}, 1, TAPE_COMPRESSION_NONE},
  };
  const tape_meta meta = {
      .uuid = uuid,
      .types = types,
      .type_count = 2,
      .topics = topics,
      .topic_count = 2,
      .index_segments = nullptr,
      .index_segment_count = 0,
  };
  size_t size;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_OK);
  types[1].id = 1;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_INVALID);
  types[1].id = 2;
  topics[1].id = 0;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_INVALID);
  topics[1].id = 1;
  topics[1].name = topics[0].name;
  uint8_t bytes[128];
  Stream s = {.data = bytes, .size = sizeof bytes};
  ASSERT_EQ(tape_meta_write_stream(&meta, writeTwo, &s), TAPE_INVALID);
  ASSERT_EQ(s.pos, 0u);
  topics[1].name.size = UINT32_MAX;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_OVERFLOW);
}

struct Ranges {
  size_t count;
  uint64_t offsets[4];
  uint64_t lengths[4];
};

static tape_status collect(void* const context, const uint64_t offset, const uint64_t length) {
  Ranges* const r = static_cast<Ranges*>(context);
  if (r->count == 4) {
    return TAPE_IO_ERROR;
  }
  r->offsets[r->count] = offset;
  r->lengths[r->count++] = length;
  return TAPE_OK;
}

TEST(Meta, SparseIndex) {
  tape_index_segment segments[] = {
      {7, 16, 60, {100, 119}, {80, 110}},
      {8, 76, 60, {100, 110}, {100, 110}},
      {7, 136, 60, {120, 139}, {95, 125}},
  };
  tape_meta meta = {{}, nullptr, 0, nullptr, 0, segments, 0};
  const tape_time_range time = {100, 100};
  Ranges r = {};
  ASSERT_EQ(
      tape_meta_plan_index_read(&meta, 15, 7, TAPE_PUBLISH_TIME, time, collect, &r),
      TAPE_TRUNCATED);
  ASSERT_EQ(tape_meta_plan_index_read(&meta, 16, 7, TAPE_PUBLISH_TIME, time, collect, &r), TAPE_OK);
  ASSERT_FALSE(r.count);
  ASSERT_EQ(
      tape_meta_plan_index_read(&meta, 212, 7, TAPE_PUBLISH_TIME, time, collect, &r),
      TAPE_OK);
  ASSERT_EQ(r.count, 1u);
  ASSERT_EQ(r.offsets[0], 16u);
  ASSERT_EQ(r.lengths[0], 196u);
  meta.index_segment_count = 3;
  r = Ranges{};
  ASSERT_EQ(
      tape_meta_plan_index_read(&meta, 212, 7, TAPE_PUBLISH_TIME, time, collect, &r),
      TAPE_OK);
  ASSERT_EQ(r.count, 2u);
  ASSERT_EQ(r.offsets[0], 16u);
  ASSERT_EQ(r.lengths[0], 60u);
  ASSERT_EQ(r.offsets[1], 196u);
  ASSERT_EQ(r.lengths[1], 16u);
  r = Ranges{};
  ASSERT_EQ(tape_meta_plan_index_read(&meta, 212, 7, TAPE_SOURCE_TIME, time, collect, &r), TAPE_OK);
  ASSERT_EQ(r.count, 2u);
  ASSERT_EQ(r.offsets[0], 16u);
  ASSERT_EQ(r.lengths[0], 60u);
  ASSERT_EQ(r.offsets[1], 136u);
  ASSERT_EQ(r.lengths[1], 76u);
  r = Ranges{};
  ASSERT_EQ(tape_meta_plan_index_read(&meta, 196, 9, TAPE_SOURCE_TIME, time, collect, &r), TAPE_OK);
  ASSERT_FALSE(r.count);
  segments[1].length = 32;
  ASSERT_EQ(
      tape_meta_plan_index_read(&meta, 196, 9, TAPE_SOURCE_TIME, time, collect, &r),
      TAPE_INVALID);
  segments[1].length = 60;
  segments[2].offset = 196;
  ASSERT_EQ(tape_meta_plan_index_read(&meta, 168, 9, TAPE_SOURCE_TIME, time, collect, &r), TAPE_OK);
  ASSERT_EQ(r.count, 1u);
  ASSERT_EQ(r.offsets[0], 136u);
  ASSERT_EQ(r.lengths[0], 32u);
  r.count = 4;
  ASSERT_EQ(
      tape_meta_plan_index_read(&meta, 196, 7, TAPE_SOURCE_TIME, time, collect, &r),
      TAPE_IO_ERROR);
}

TEST(Meta, CoveredPrefix) {
  const tape_index_segment segments[] = {
      {7, 76, 60, {10, 11}, {20, 21}},
      {7, 196, 60, {12, 13}, {22, 23}},
  };
  const tape_meta meta = {{}, nullptr, 0, nullptr, 0, segments, 2};
  const tape_time_range time = {10, 10};
  Ranges r = {};
  ASSERT_EQ(
      tape_meta_plan_index_read(&meta, 316, 7, TAPE_PUBLISH_TIME, time, collect, &r),
      TAPE_OK);
  ASSERT_EQ(r.count, 2u);
  ASSERT_EQ(r.offsets[0], 76u);
  ASSERT_EQ(r.lengths[0], 60u);
  ASSERT_EQ(r.offsets[1], 256u);
  ASSERT_EQ(r.lengths[1], 60u);
  // A segment past the snapshot cannot establish coverage of the gap.
  r = Ranges{};
  ASSERT_EQ(tape_meta_plan_index_read(&meta, 228, 7, TAPE_SOURCE_TIME, time, collect, &r), TAPE_OK);
  ASSERT_EQ(r.count, 1u);
  ASSERT_EQ(r.offsets[0], 136u);
  ASSERT_EQ(r.lengths[0], 92u);
}

TEST(Meta, SegmentFormat) {
  const tape_type_descriptor type = {.id = 1,
                                     .name = {"T", 1},
                                     .encoding = {"raw", 3},
                                     .schema = {}};
  const tape_topic_descriptor topic = {7, {"/imu", 4}, 1, TAPE_COMPRESSION_NONE};
  tape_index_segment segments[] = {
      {7, 0x1020304050606f4ULL, 60, {1, 2}, {3, 4}},
      {7, 16, 60, {1, 2}, {3, 4}},
  };
  tape_meta meta = {
      .uuid = uuid,
      .types = &type,
      .type_count = 1,
      .topics = &topic,
      .topic_count = 1,
      .index_segments = segments,
      .index_segment_count = 1,
  };
  const uint8_t record[] = {
      3, 52, 0, 0, 0, 7, 0, 0, 0, 244, 6, 6, 5, 4, 3, 2, 1, 60, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
      0, 0,  0, 0, 2, 0, 0, 0, 0, 0,   0, 0, 3, 0, 0, 0, 0, 0,  0, 0, 4, 0, 0, 0, 0, 0, 0, 0,
  };
  uint8_t bytes[128];
  size_t size;
  ASSERT_EQ(tape_meta_write_buffer(&meta, bytes, sizeof bytes, &size), TAPE_OK);
  const size_t prefix = size - sizeof record;
  ASSERT_EQ(memcmp(bytes + prefix, record, sizeof record), 0);
  const tape_meta* decoded;
  tape_meta expected = meta;
  expected.index_segment_count = 0;
  for (size_t n = prefix + 1; n < size; ++n) {
    ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, n}, &decoded), TAPE_TRUNCATED);
    ASSERT_EQ(tape_meta_read_buffer_prefix(tape_bytes_view{bytes, n}, &decoded), TAPE_OK);
    sameMeta(&expected, decoded);
    tape_meta_free(decoded);
    Stream s = {.data = bytes, .size = n};
    ASSERT_EQ(tape_meta_read_stream(readOne, &s, &decoded), TAPE_TRUNCATED);
    s.pos = 0;
    ASSERT_EQ(tape_meta_read_stream_prefix(readOne, &s, &decoded), TAPE_OK);
    sameMeta(&expected, decoded);
    tape_meta_free(decoded);
  }
  FILE* const file = tmpfile();
  ASSERT_TRUE(file);
  ASSERT_EQ(fwrite(bytes, 1, size - 1, file), size - 1);
  ASSERT_EQ(fseek(file, 0, SEEK_SET), 0);
  ASSERT_EQ(tape_meta_read_file_prefix(file, &decoded), TAPE_OK);
  ASSERT_EQ(fclose(file), 0);
  sameMeta(&expected, decoded);
  tape_meta_free(decoded);
  bytes[prefix + 5] = 8;
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{bytes, size}, &decoded), TAPE_INVALID);
  ASSERT_EQ(tape_meta_read_buffer_prefix(tape_bytes_view{bytes, size}, &decoded), TAPE_INVALID);
  meta.index_segment_count = 2;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_INVALID);
  meta.index_segment_count = 1;
  segments[0].offset = 17;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_INVALID);
  segments[0].offset = UINT64_MAX - 59;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_INVALID);
  segments[0].offset = 16;
  segments[0].source.min = 5;
  ASSERT_EQ(tape_meta_encoded_size(&meta, &size), TAPE_INVALID);
}
