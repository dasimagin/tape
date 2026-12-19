#include "core/src/meta.h"
#include "core/src/meta_file.h"

#include "core/tests/test_helpers.h"

static_assert(sizeof(tape_compression) == 2);
static_assert(sizeof(tape_uuid) == 16);

static void same_bytes(tape_bytes_view a, tape_bytes_view b) {
  CHECK(a.size == b.size);
  if (a.size) {
    CHECK(memcmp(a.data, b.data, a.size) == 0);
  } else {
    CHECK(b.data == nullptr);
  }
}

static void same_string(tape_string_view a, tape_string_view b) {
  CHECK(a.size == b.size);
  CHECK(memcmp(a.data, b.data, a.size) == 0);
}

static void same_meta(const tape_meta *expected, const tape_meta *actual) {
  CHECK(actual);
  CHECK(memcmp(expected->uuid.bytes, actual->uuid.bytes, 16) == 0);
  CHECK(actual->type_count == expected->type_count);
  CHECK(actual->topic_count == expected->topic_count);
  CHECK(actual->index_segment_count == expected->index_segment_count);
  for (size_t i = 0; i < actual->index_segment_count; ++i) {
    const tape_index_segment *a = &expected->index_segments[i];
    const tape_index_segment *b = &actual->index_segments[i];
    CHECK(a->topic_id == b->topic_id);
    CHECK(a->offset == b->offset && a->length == b->length);
    CHECK(a->publish.min == b->publish.min && a->publish.max == b->publish.max);
    CHECK(a->source.min == b->source.min && a->source.max == b->source.max);
  }
  for (size_t i = 0; i < actual->type_count; ++i) {
    const tape_type_descriptor *a = &expected->types[i];
    const tape_type_descriptor *b = &actual->types[i];
    CHECK(a->id == b->id);
    same_string(a->encoding, b->encoding);
    same_string(a->name, b->name);
    same_bytes(a->schema, b->schema);
  }
  for (size_t i = 0; i < actual->topic_count; ++i) {
    const tape_topic_descriptor *a = &expected->topics[i];
    const tape_topic_descriptor *b = &actual->topics[i];
    CHECK(a->id == b->id);
    CHECK(a->type_id == b->type_id);
    CHECK(a->compression == b->compression);
    same_string(a->name, b->name);
  }
}

static void round_trip(void) {
  const uint8_t schema[9000] = {0x12, 0, 0xab, [8999] = 0xfe};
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
  CHECK(tape_meta_encoded_size(&original, &size) == TAPE_OK);
  uint8_t *bytes = malloc(size);
  CHECK(bytes);
  memset(bytes, 0xaa, size);
  CHECK(tape_meta_write_buffer(&original, bytes, size - 1, &written) ==
        TAPE_NO_SPACE);
  CHECK(written == 0);
  for (size_t i = 0; i < size; ++i) {
    CHECK(bytes[i] == 0xaa);
  }
  CHECK(tape_meta_write_buffer(&original, bytes, size, &written) == TAPE_OK);
  CHECK(written == size);
  const tape_meta *decoded;
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, size}, &decoded) ==
        TAPE_OK);
  same_meta(&original, decoded);
  CHECK(decoded->types[0].encoding.data == (const char *)bytes + 29);
  CHECK(decoded->types[0].name.data == (const char *)bytes + 36);
  CHECK(decoded->types[0].schema.data == bytes + 49);
  tape_meta_free(decoded);

  stream s = {.data = malloc(size), .size = size};
  CHECK(s.data);
  CHECK(tape_meta_write_stream(&original, write_two, &s) == TAPE_OK);
  CHECK(s.pos == size && memcmp(s.data, bytes, size) == 0);
  CHECK(tape_meta_write_stream(&original, write_two, &s) == TAPE_IO_ERROR);
  const tape_meta header = {.uuid = uuid};
  s.pos = 0;
  memset(s.data, 0xaa, size);
  CHECK(tape_meta_write_stream(&header, write_two, &s) == TAPE_OK);
  for (size_t i = 0; i < original.type_count; ++i) {
    CHECK(tape_meta_append_type(&types[i], write_two, &s) == TAPE_OK);
  }
  for (size_t i = 0; i < original.topic_count; ++i) {
    CHECK(tape_meta_append_topic(&topics[i], write_two, &s) == TAPE_OK);
  }
  for (size_t i = 0; i < original.index_segment_count; ++i) {
    CHECK(tape_meta_append_segment(&segments[i], write_two, &s) == TAPE_OK);
  }
  CHECK(s.pos == size && memcmp(s.data, bytes, size) == 0);
  s.pos = 0;
  CHECK(tape_meta_read_stream(read_one, &s, &decoded) == TAPE_OK);
  free(s.data);
  same_meta(&original, decoded);
  tape_meta_free(decoded);

  FILE *file = tmpfile();
  CHECK(file);
  // Register a second type and its topics after publishing the first segment.
  CHECK(tape_meta_write_file(&header, file) == TAPE_OK);
  CHECK(tape_meta_append_type_file(&types[0], file) == TAPE_OK);
  CHECK(tape_meta_append_topic_file(&topics[0], file) == TAPE_OK);
  CHECK(tape_meta_append_segment_file(&segments[0], file) == TAPE_OK);
  for (size_t i = 1; i < original.type_count; ++i) {
    CHECK(tape_meta_append_type_file(&types[i], file) == TAPE_OK);
  }
  for (size_t i = 1; i < original.topic_count; ++i) {
    CHECK(tape_meta_append_topic_file(&topics[i], file) == TAPE_OK);
  }
  for (size_t i = 1; i < original.index_segment_count; ++i) {
    CHECK(tape_meta_append_segment_file(&segments[i], file) == TAPE_OK);
  }
  CHECK(fseek(file, 0, SEEK_SET) == 0);
  CHECK(tape_meta_read_file(file, &decoded) == TAPE_OK);
  CHECK(fclose(file) == 0);
  same_meta(&original, decoded);
  tape_meta_free(decoded);
  free(bytes);
}

// Independent wire fixture, including the /imu example from the format page.
static void wire_format(void) {
  uint8_t bytes[] = {
      0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0x7c, 0xde, 0x8f, 0x10, 0x32,
      0x54, 0x76, 0x98, 0xba, 0xdc, 1,    20,   0,    0,    0,    5,
      0,    0,    0,    3,    0,    0,    0,    'p',  'b',  'f',  1,
      0,    0,    0,    'T',  0,    0,    0,    0,    2,    18,   0,
      0,    0,    7,    0,    0,    0,    5,    0,    0,    0,    2,
      0,    4,    0,    0,    0,    '/',  'i',  'm',  'u',
  };
  const tape_meta *meta;
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, sizeof bytes}, &meta) ==
        TAPE_OK);
  CHECK(memcmp(meta->uuid.bytes, uuid.bytes, 16) == 0);
  CHECK(meta->type_count == 1 && meta->types[0].id == 5);
  same_string((tape_string_view){"pbf", 3}, meta->types[0].encoding);
  CHECK(meta->topic_count == 1 && meta->topics[0].id == 7);
  CHECK(meta->topics[0].type_id == 5);
  CHECK(meta->topics[0].compression == TAPE_COMPRESSION_ZSTD);
  same_string((tape_string_view){"/imu", 4}, meta->topics[0].name);
  uint8_t encoded[sizeof bytes];
  size_t written;
  CHECK(tape_meta_write_buffer(meta, encoded, sizeof encoded, &written) ==
        TAPE_OK);
  CHECK(written == sizeof bytes && memcmp(bytes, encoded, written) == 0);

  // Forward references are resolved after the last record.
  memcpy(encoded + 16, bytes + 41, 23);
  memcpy(encoded + 39, bytes + 16, 25);
  const tape_meta *reordered;
  CHECK(tape_meta_read_buffer((tape_bytes_view){encoded, sizeof encoded},
                              &reordered) == TAPE_OK);
  same_meta(meta, reordered);
  tape_meta_free(reordered);
  tape_meta_free(meta);

  for (size_t n = 0; n < sizeof bytes; ++n) {
    // A prefix ending at a record boundary is a valid shorter tape.
    tape_status expected = (n == 16 || n == 41) ? TAPE_OK : TAPE_TRUNCATED;
    CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, n}, &meta) ==
          expected);
    CHECK((meta != nullptr) == (expected == TAPE_OK));
    tape_meta_free(meta);
    stream s = {.data = bytes, .size = n};
    CHECK(tape_meta_read_stream(read_one, &s, &meta) == expected);
    CHECK((meta != nullptr) == (expected == TAPE_OK));
    tape_meta_free(meta);
  }
  CHECK(tape_meta_read_stream(fail_read, nullptr, &meta) == TAPE_IO_ERROR);
  CHECK(tape_meta_read_stream_prefix(fail_read, nullptr, &meta) ==
        TAPE_IO_ERROR);
  CHECK(tape_meta_read_buffer_prefix((tape_bytes_view){bytes, 5}, &meta) ==
        TAPE_TRUNCATED);
  CHECK(!meta);
  bytes[50] = 9; // missing type
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, sizeof bytes}, &meta) ==
        TAPE_INVALID);
  bytes[50] = 5;
  bytes[55] = 1; // unknown compression with a valid low byte
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, sizeof bytes}, &meta) ==
        TAPE_INVALID);
  stream invalid = {.data = bytes, .size = sizeof bytes};
  CHECK(tape_meta_read_stream(read_one, &invalid, &meta) == TAPE_INVALID);
  bytes[55] = 0;
  bytes[56] = 0xff; // name extends past the record
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, sizeof bytes}, &meta) ==
        TAPE_INVALID);
  bytes[56] = 4;
  bytes[25] = 0xff; // encoding extends past the record
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, sizeof bytes}, &meta) ==
        TAPE_INVALID);
  bytes[25] = 3;
  bytes[32] = 0xff; // type name extends past the record
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, sizeof bytes}, &meta) ==
        TAPE_INVALID);
  bytes[32] = 1;
  bytes[37] = 0xff; // schema extends past the record
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, sizeof bytes}, &meta) ==
        TAPE_INVALID);
}

static void file_header(void) {
  tape_meta meta = {.uuid = uuid};
  uint8_t bytes[16];
  size_t size;
  CHECK(tape_meta_write_buffer(&meta, bytes, sizeof bytes, &size) == TAPE_OK);
  CHECK(size == 16 && memcmp(bytes, uuid.bytes, 16) == 0);
  const tape_meta *decoded;
  for (size_t n = 0; n < sizeof bytes; ++n) {
    stream s = {.data = bytes, .size = n};
    CHECK(tape_meta_read_stream_prefix(read_one, &s, &decoded) ==
          TAPE_TRUNCATED);
    CHECK(!decoded);
    CHECK(tape_meta_read_buffer_prefix((tape_bytes_view){bytes, n}, &decoded) ==
          TAPE_TRUNCATED);
    CHECK(!decoded);
  }
  for (size_t i = 6; i <= 8; i += 2) {
    meta.uuid = uuid;
    meta.uuid.bytes[i] = 0;
    CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_INVALID);
    tape_bytes_view bad = {meta.uuid.bytes, 16};
    CHECK(tape_meta_read_buffer(bad, &decoded) == TAPE_INVALID);
    stream s = {.data = meta.uuid.bytes, .size = 16};
    CHECK(tape_meta_read_stream_prefix(read_one, &s, &decoded) == TAPE_INVALID);
  }
}

static void append_errors(void) {
  uint8_t bytes[32];
  stream s = {.data = bytes, .size = sizeof bytes};
  tape_type_descriptor type = {
      .name = {"T", 1}, .encoding = {"raw", 3}, .schema = {nullptr, 1}};
  tape_topic_descriptor topic = {};
  CHECK(tape_meta_append_type(&type, write_two, &s) == TAPE_INVALID);
  CHECK(tape_meta_append_topic(&topic, write_two, &s) == TAPE_INVALID);
  type.schema = (tape_bytes_view){bytes, UINT32_MAX};
  topic.name = (tape_string_view){"/imu", UINT32_MAX};
  CHECK(tape_meta_append_type(&type, write_two, &s) == TAPE_OVERFLOW);
  CHECK(tape_meta_append_topic(&topic, write_two, &s) == TAPE_OVERFLOW);
  CHECK(s.pos == 0);

  type.schema = (tape_bytes_view){};
  type.encoding = (tape_string_view){"x", UINT32_MAX};
  CHECK(tape_meta_append_type(&type, write_two, &s) == TAPE_OVERFLOW);
  type.encoding = (tape_string_view){nullptr, 1};
  CHECK(tape_meta_append_type(&type, write_two, &s) == TAPE_INVALID);
  type.encoding = (tape_string_view){"a\0b", 3};
  CHECK(tape_meta_append_type(&type, write_two, &s) == TAPE_INVALID);
  type.encoding = (tape_string_view){"raw", 3};
  topic.name.size = 4;
  topic.compression = (tape_compression)3;
  CHECK(tape_meta_append_topic(&topic, write_two, &s) == TAPE_INVALID);
  CHECK(s.pos == 0);
  topic.compression = TAPE_COMPRESSION_NONE;
  CHECK(tape_meta_append_type_file(&type, nullptr) == TAPE_INVALID);
  CHECK(tape_meta_append_topic_file(&topic, nullptr) == TAPE_INVALID);
  s.size = 2;
  CHECK(tape_meta_append_type(&type, write_two, &s) == TAPE_IO_ERROR);
  s.pos = 0;
  CHECK(tape_meta_append_topic(&topic, write_two, &s) == TAPE_IO_ERROR);
}

static void invalid_descriptors(void) {
  tape_type_descriptor types[] = {
      {.id = 1, .name = {"a", 1}, .encoding = {"raw", 3}},
      {.id = 2, .name = {"b", 1}, .encoding = {"raw", 3}},
  };
  tape_topic_descriptor topics[] = {
      {0, {"/a", 2}, 2, TAPE_COMPRESSION_NONE},
      {1, {"/b", 2}, 1, TAPE_COMPRESSION_NONE},
  };
  tape_meta meta = {
      .uuid = uuid,
      .types = types,
      .type_count = 2,
      .topics = topics,
      .topic_count = 2,
  };
  size_t size;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_OK);
  types[1].id = 1;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_INVALID);
  types[1].id = 2;
  topics[1].id = 0;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_INVALID);
  topics[1].id = 1;
  topics[1].name = topics[0].name;
  uint8_t bytes[128];
  stream s = {.data = bytes, .size = sizeof bytes};
  CHECK(tape_meta_write_stream(&meta, write_two, &s) == TAPE_INVALID);
  CHECK(s.pos == 0);
  topics[1].name.size = UINT32_MAX;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_OVERFLOW);
}

typedef struct {
  size_t count;
  uint64_t offsets[4];
  uint64_t lengths[4];
} ranges;

static tape_status collect(void *context, uint64_t offset, uint64_t length) {
  ranges *r = context;
  if (r->count == 4) {
    return TAPE_IO_ERROR;
  }
  r->offsets[r->count] = offset;
  r->lengths[r->count++] = length;
  return TAPE_OK;
}

static void sparse_index(void) {
  tape_index_segment segments[] = {
      {7, 16, 60, {100, 119}, {80, 110}},
      {8, 76, 60, {100, 110}, {100, 110}},
      {7, 136, 60, {120, 139}, {95, 125}},
  };
  tape_meta meta = {.index_segments = segments};
  tape_time_range time = {100, 100};
  ranges r = {};
  CHECK(tape_meta_plan_index_read(&meta, 15, 7, TAPE_PUBLISH_TIME, time,
                                  collect, &r) == TAPE_TRUNCATED);
  CHECK(tape_meta_plan_index_read(&meta, 16, 7, TAPE_PUBLISH_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(!r.count);
  CHECK(tape_meta_plan_index_read(&meta, 212, 7, TAPE_PUBLISH_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(r.count == 1 && r.offsets[0] == 16 && r.lengths[0] == 196);
  meta.index_segment_count = 3;
  r = (ranges){};
  CHECK(tape_meta_plan_index_read(&meta, 212, 7, TAPE_PUBLISH_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(r.count == 2 && r.offsets[0] == 16 && r.lengths[0] == 60);
  CHECK(r.offsets[1] == 196 && r.lengths[1] == 16);
  r = (ranges){};
  CHECK(tape_meta_plan_index_read(&meta, 212, 7, TAPE_SOURCE_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(r.count == 2 && r.offsets[0] == 16 && r.lengths[0] == 60);
  CHECK(r.offsets[1] == 136 && r.lengths[1] == 76);
  r = (ranges){};
  CHECK(tape_meta_plan_index_read(&meta, 196, 9, TAPE_SOURCE_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(!r.count);
  segments[1].length = 32;
  CHECK(tape_meta_plan_index_read(&meta, 196, 9, TAPE_SOURCE_TIME, time,
                                  collect, &r) == TAPE_INVALID);
  segments[1].length = 60;
  segments[2].offset = 196;
  CHECK(tape_meta_plan_index_read(&meta, 168, 9, TAPE_SOURCE_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(r.count == 1 && r.offsets[0] == 136 && r.lengths[0] == 32);
  r.count = 4;
  CHECK(tape_meta_plan_index_read(&meta, 196, 7, TAPE_SOURCE_TIME, time,
                                  collect, &r) == TAPE_IO_ERROR);
}

static void covered_prefix(void) {
  tape_index_segment segments[] = {
      {7, 76, 60, {10, 11}, {20, 21}},
      {7, 196, 60, {12, 13}, {22, 23}},
  };
  tape_meta meta = {.index_segments = segments, .index_segment_count = 2};
  tape_time_range time = {10, 10};
  ranges r = {};
  CHECK(tape_meta_plan_index_read(&meta, 316, 7, TAPE_PUBLISH_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(r.count == 2 && r.offsets[0] == 76 && r.lengths[0] == 60);
  CHECK(r.offsets[1] == 256 && r.lengths[1] == 60);
  // A segment past the snapshot cannot establish coverage of the gap.
  r = (ranges){};
  CHECK(tape_meta_plan_index_read(&meta, 228, 7, TAPE_SOURCE_TIME, time,
                                  collect, &r) == TAPE_OK);
  CHECK(r.count == 1 && r.offsets[0] == 136 && r.lengths[0] == 92);
}

static void segment_format(void) {
  tape_type_descriptor type = {
      .id = 1, .name = {"T", 1}, .encoding = {"raw", 3}};
  tape_topic_descriptor topic = {7, {"/imu", 4}, 1, TAPE_COMPRESSION_NONE};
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
      3, 52, 0, 0, 0, 7, 0, 0, 0, 244, 6, 6, 5, 4, 3, 2, 1, 60, 0,
      0, 0,  0, 0, 0, 0, 1, 0, 0, 0,   0, 0, 0, 0, 2, 0, 0, 0,  0,
      0, 0,  0, 3, 0, 0, 0, 0, 0, 0,   0, 4, 0, 0, 0, 0, 0, 0,  0,
  };
  uint8_t bytes[128];
  size_t size;
  CHECK(tape_meta_write_buffer(&meta, bytes, sizeof bytes, &size) == TAPE_OK);
  size_t prefix = size - sizeof record;
  CHECK(memcmp(bytes + prefix, record, sizeof record) == 0);
  const tape_meta *decoded;
  tape_meta expected = meta;
  expected.index_segment_count = 0;
  for (size_t n = prefix + 1; n < size; ++n) {
    CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, n}, &decoded) ==
          TAPE_TRUNCATED);
    CHECK(tape_meta_read_buffer_prefix((tape_bytes_view){bytes, n}, &decoded) ==
          TAPE_OK);
    same_meta(&expected, decoded);
    tape_meta_free(decoded);
    stream s = {.data = bytes, .size = n};
    CHECK(tape_meta_read_stream(read_one, &s, &decoded) == TAPE_TRUNCATED);
    s.pos = 0;
    CHECK(tape_meta_read_stream_prefix(read_one, &s, &decoded) == TAPE_OK);
    same_meta(&expected, decoded);
    tape_meta_free(decoded);
  }
  FILE *file = tmpfile();
  CHECK(file && fwrite(bytes, 1, size - 1, file) == size - 1);
  CHECK(fseek(file, 0, SEEK_SET) == 0);
  CHECK(tape_meta_read_file_prefix(file, &decoded) == TAPE_OK);
  CHECK(fclose(file) == 0);
  same_meta(&expected, decoded);
  tape_meta_free(decoded);
  bytes[prefix + 5] = 8;
  CHECK(tape_meta_read_buffer((tape_bytes_view){bytes, size}, &decoded) ==
        TAPE_INVALID);
  CHECK(tape_meta_read_buffer_prefix((tape_bytes_view){bytes, size},
                                     &decoded) == TAPE_INVALID);
  meta.index_segment_count = 2;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_INVALID);
  meta.index_segment_count = 1;
  segments[0].offset = 17;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_INVALID);
  segments[0].offset = UINT64_MAX - 59;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_INVALID);
  segments[0].offset = 16;
  segments[0].source.min = 5;
  CHECK(tape_meta_encoded_size(&meta, &size) == TAPE_INVALID);
}

int main(void) {
  file_header();
  round_trip();
  wire_format();
  invalid_descriptors();
  append_errors();
  sparse_index();
  covered_prefix();
  segment_format();
  return 0;
}
