#include "core/src/data_file.h"
#include "core/tests/test_helpers.h"
#include <array>

static const tape_type_descriptor type = {
    .id = 5,
    .name = {"robot.Imu", 9},
    .encoding = {"raw", 3},
    .schema = {},
};
static const tape_topic_descriptor topics[] = {
    {7, {"/raw", 4}, 5, TAPE_COMPRESSION_NONE},
    {8, {"/lz4", 4}, 5, TAPE_COMPRESSION_LZ4},
    {9, {"/zstd", 5}, 5, TAPE_COMPRESSION_ZSTD},
};

static tape_meta metadata(void) { return tape_meta{uuid, &type, 1, topics, 3, nullptr, 0}; }

static constexpr auto payload = [] {
  std::array<uint8_t, 4096> bytes{1, 0, 2};
  bytes.back() = 0xff;
  return bytes;
}();
static const tape_message messages[] = {
    {0, 119, 80, {payload.data(), payload.size()}},
    {0, 100, 110, {}},
    {0, 105, 90, {payload.data(), 3}},
};

static void checkChunk(const tape_chunk chunk, const tape_chunk_descriptor entry) {
  ASSERT_EQ(chunk.descriptor.topic_id, entry.topic_id);
  ASSERT_EQ(chunk.descriptor.offset, entry.offset);
  ASSERT_EQ(chunk.descriptor.length, entry.length);
  ASSERT_EQ(chunk.descriptor.publish.min, 100u);
  ASSERT_EQ(chunk.descriptor.publish.max, 119u);
  ASSERT_EQ(chunk.descriptor.source.min, 80u);
  ASSERT_EQ(chunk.descriptor.source.max, 110u);
  ASSERT_EQ(chunk.descriptor.message_count, 3u);
  ASSERT_EQ(chunk.body.size, 3 * 24 + payload.size() + 3);
  tape_bytes_view cursor = chunk.body;
  tape_message message;
  for (size_t i = 0; i < 3; ++i) {
    ASSERT_EQ(tape_message_next(&cursor, &message), TAPE_OK);
    ASSERT_EQ(message.publish_ts, messages[i].publish_ts);
    ASSERT_EQ(message.source_ts, messages[i].source_ts);
    ASSERT_EQ(message.payload.size, messages[i].payload.size);
    if (message.payload.size) {
      ASSERT_EQ(memcmp(message.payload.data, messages[i].payload.data, message.payload.size), 0);
    }
  }
  ASSERT_EQ(tape_message_next(&cursor, &message), TAPE_EOF);
}

TEST(Data, WireFormat) {
  const uint8_t expected[] = {
      7,   0, 0, 0, 1, 0, 0, 0, 0,  0, 0, 0, 27, 0, 0, 0, 0, 0, 0, 0, 27, 0, 0, 0, 0, 0, 0, 0,
      105, 0, 0, 0, 0, 0, 0, 0, 90, 0, 0, 0, 0,  0, 0, 0, 3, 0, 0, 0, 0,  0, 0, 0, 1, 0, 2,
  };
  const tape_meta meta = metadata();
  uint8_t bytes[16 + sizeof expected];
  tape_data_writer w;
  ASSERT_EQ(tape_data_write_buffer(&meta, bytes, sizeof bytes, &w), TAPE_OK);
  tape_chunk_descriptor entry;
  ASSERT_EQ(tape_data_append_chunk(&w, 7, messages + 2, 1, &entry), TAPE_OK);
  ASSERT_EQ(entry.offset, 16u);
  ASSERT_EQ(entry.length, sizeof expected);
  ASSERT_EQ(w.offset, sizeof bytes);
  ASSERT_EQ(memcmp(bytes, uuid.bytes, 16), 0);
  ASSERT_EQ(memcmp(bytes + 16, expected, sizeof expected), 0);
  tape_data_writer_close(&w);
  tape_data_reader r;
  ASSERT_EQ(tape_data_read_buffer(&meta, tape_bytes_view{bytes, sizeof bytes}, 27, &r), TAPE_OK);
  tape_chunk chunk;
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_OK);
  tape_message message;
  ASSERT_EQ(tape_message_next(&chunk.body, &message), TAPE_OK);
  ASSERT_EQ(message.payload.data, bytes + 16 + 28 + 24);
  tape_data_reader_close(&r);
}

class DataRoundTrip : public testing::TestWithParam<tape_topic_id> {};

TEST_P(DataRoundTrip, RoundTrip) {
  const auto topic = GetParam();
  const tape_meta meta = metadata();
  uint8_t buffer[8192], streamed[8192];
  tape_data_writer w;
  tape_chunk_descriptor entry;
  ASSERT_EQ(tape_data_write_buffer(&meta, buffer, sizeof buffer, &w), TAPE_OK);
  ASSERT_EQ(tape_data_append_chunk(&w, topic, messages, 3, &entry), TAPE_OK);
  const size_t size = w.offset;
  ASSERT_EQ(entry.offset, 16u);
  ASSERT_EQ(entry.length, size - 16);
  ASSERT_EQ(entry.topic_id, topic);
  ASSERT_EQ(entry.message_count, 3u);
  ASSERT_EQ(entry.publish.min, 100u);
  ASSERT_EQ(entry.publish.max, 119u);
  ASSERT_EQ(entry.source.min, 80u);
  ASSERT_EQ(entry.source.max, 110u);
  if (topic != 7) {
    ASSERT_LT(size, payload.size());
  }
  tape_data_writer_close(&w);

  tape_data_reader r;
  tape_chunk chunk;
  ASSERT_EQ(
      tape_data_read_buffer(&meta, tape_bytes_view{buffer, size}, sizeof buffer, &r),
      TAPE_OK);
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_OK);
  checkChunk(chunk, entry);
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_EOF);
  ASSERT_EQ(tape_data_read_indexed(&r, &entry, &chunk), TAPE_OK);
  checkChunk(chunk, entry);
  tape_data_reader_close(&r);

  Stream s = {streamed, size, 0};
  ASSERT_EQ(tape_data_write_stream(&meta, writeTwo, &s, &w), TAPE_OK);
  ASSERT_EQ(tape_data_append_chunk(&w, topic, messages, 3, &entry), TAPE_OK);
  ASSERT_EQ(s.pos, size);
  ASSERT_EQ(memcmp(buffer, streamed, size), 0);
  tape_data_writer_close(&w);
  s.pos = 0;
  ASSERT_EQ(tape_data_read_stream(&meta, readOne, &s, sizeof buffer, &r), TAPE_OK);
  ASSERT_EQ(s.pos, 16u);
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_OK);
  checkChunk(chunk, entry);
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_EOF);
  tape_data_reader_close(&r);

  FILE* const file = tmpfile();
  ASSERT_TRUE(file);
  ASSERT_EQ(tape_data_write_file(&meta, file, &w), TAPE_OK);
  ASSERT_EQ(tape_data_append_chunk(&w, topic, messages, 3, &entry), TAPE_OK);
  tape_data_writer_close(&w);
  ASSERT_EQ(fseek(file, 0, SEEK_SET), 0);
  ASSERT_EQ(tape_data_read_file(&meta, file, sizeof buffer, &r), TAPE_OK);
  ASSERT_EQ(tape_data_read_indexed(&r, &entry, &chunk), TAPE_OK);
  checkChunk(chunk, entry);
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_EOF);
  tape_data_reader_close(&r);
  ASSERT_EQ(fclose(file), 0);

  // A short destination cannot publish even the chunk header.
  memset(streamed, 0xaa, size);
  ASSERT_EQ(tape_data_write_buffer(&meta, streamed, size - 1, &w), TAPE_OK);
  ASSERT_EQ(tape_data_append_chunk(&w, topic, messages, 3, &entry), TAPE_TOO_LARGE);
  ASSERT_EQ(w.offset, 16u);
  for (size_t i = 16; i < size; ++i) {
    ASSERT_EQ(streamed[i], 0xaa);
  }
  tape_data_writer_close(&w);

  for (size_t n = 0; n < size; ++n) {
    const tape_status status =
        tape_data_read_buffer(&meta, tape_bytes_view{buffer, n}, sizeof buffer, &r);
    if (n < 16) {
      ASSERT_EQ(status, TAPE_CORRUPTED);
      continue;
    }
    ASSERT_EQ(status, TAPE_OK);
    ASSERT_EQ(tape_data_next(&r, &chunk), (n == 16 ? TAPE_EOF : TAPE_CORRUPTED));
    tape_data_reader_close(&r);
  }
  s.data = buffer;
  s.size = size - 1;
  s.pos = 0;
  ASSERT_EQ(tape_data_read_stream(&meta, readOne, &s, sizeof buffer, &r), TAPE_OK);
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_CORRUPTED);
  tape_data_reader_close(&r);
  if (topic != 7) {
    memset(buffer + 44, 0, size - 44);
    ASSERT_EQ(
        tape_data_read_buffer(&meta, tape_bytes_view{buffer, size}, sizeof buffer, &r),
        TAPE_OK);
    ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_CORRUPTED);
    tape_data_reader_close(&r);
  }
}

// Independent literal-only blocks verify codec selection even when the
// compressed representation is larger than the original message.
TEST(Data, CompressedFixtures) {
  const uint8_t lz4[] = {0xf0, 12};
  const uint8_t zstd[] = {0x28, 0xb5, 0x2f, 0xfd, 0x20, 27, 0xd9, 0, 0};
  const tape_bytes_view prefixes[] = {{lz4, sizeof lz4}, {zstd, sizeof zstd}};
  const uint8_t body[] = {
      105, 0, 0, 0, 0, 0, 0, 0, 90, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 2,
  };
  const tape_meta meta = metadata();
  for (size_t i = 0; i < 2; ++i) {
    uint8_t bytes[96] = {};
    memcpy(bytes, uuid.bytes, 16);
    bytes[16] = (uint8_t)topics[i + 1].id;
    bytes[20] = 1;
    bytes[28] = (uint8_t)(prefixes[i].size + sizeof body);
    bytes[36] = sizeof body;
    memcpy(bytes + 44, prefixes[i].data, prefixes[i].size);
    memcpy(bytes + 44 + prefixes[i].size, body, sizeof body);
    const tape_bytes_view buffer = {bytes, 44u + bytes[28]};
    tape_data_reader r;
    tape_chunk chunk;
    ASSERT_EQ(tape_data_read_buffer(&meta, buffer, sizeof bytes, &r), TAPE_OK);
    ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_OK);
    ASSERT_EQ(chunk.body.size, sizeof body);
    ASSERT_EQ(memcmp(chunk.body.data, body, sizeof body), 0);
    ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_EOF);
    tape_data_reader_close(&r);
  }
}

TEST(Data, MixedRecording) {
  const tape_meta original = metadata();
  uint8_t metadata_bytes[512], index_bytes[272], bytes[16384];
  size_t written;
  ASSERT_EQ(
      tape_meta_write_buffer(&original, metadata_bytes, sizeof metadata_bytes, &written),
      TAPE_OK);
  const tape_meta* meta;
  ASSERT_EQ(tape_meta_read_buffer(tape_bytes_view{metadata_bytes, written}, &meta), TAPE_OK);
  tape_data_writer w;
  ASSERT_EQ(tape_data_write_buffer(meta, bytes, sizeof bytes, &w), TAPE_OK);
  tape_chunk_descriptor entries[4];
  const tape_topic_id ids[] = {8, 7, 9, 8};
  for (size_t i = 0; i < 4; ++i) {
    ASSERT_EQ(tape_data_append_chunk(&w, ids[i], messages, 3, &entries[i]), TAPE_OK);
  }
  const tape_bytes_view data = {bytes, w.offset};
  tape_data_writer_close(&w);
  const tape_index index = {meta->uuid, entries, 4};
  ASSERT_EQ(tape_index_write_buffer(&index, index_bytes, sizeof index_bytes, &written), TAPE_OK);
  tape_index_reader ir;
  ASSERT_EQ(tape_index_read_buffer(tape_bytes_view{index_bytes, written}, &ir), TAPE_OK);
  tape_data_reader r;
  ASSERT_EQ(tape_data_read_buffer(meta, data, sizeof bytes, &r), TAPE_OK);
  tape_chunk chunk;
  for (size_t i = 0; i < 4; ++i) {
    tape_chunk_descriptor entry;
    ASSERT_EQ(tape_index_next(&ir, &entry), TAPE_OK);
    ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_OK);
    checkChunk(chunk, entry);
    ASSERT_EQ(chunk.descriptor.topic_id, ids[i]);
    if (ids[i] == 7) {
      ASSERT_EQ(chunk.body.data, bytes + entry.offset + 28);
    }
  }
  for (size_t i = 4; i > 0; --i) {
    ASSERT_EQ(tape_data_read_indexed(&r, &entries[i - 1], &chunk), TAPE_OK);
    checkChunk(chunk, entries[i - 1]);
  }
  tape_chunk_descriptor bad = entries[0];
  bad.length++;
  ASSERT_EQ(tape_data_read_indexed(&r, &bad, &chunk), TAPE_CORRUPTED);
  bad = entries[1];
  bad.source.min++;
  ASSERT_EQ(tape_data_read_indexed(&r, &bad, &chunk), TAPE_CORRUPTED);
  tape_data_reader_close(&r);
  tape_meta_free(meta);
}

TEST(Data, InvalidData) {
  const tape_meta meta = metadata();
  tape_data_writer w;
  uint8_t bytes[256];
  tape_chunk_descriptor entry;
  ASSERT_EQ(tape_data_write_buffer(&meta, bytes, sizeof bytes, &w), TAPE_OK);
  ASSERT_EQ(tape_data_append_chunk(&w, 6, messages, 1, &entry), TAPE_INVALID);
  ASSERT_EQ(tape_data_append_chunk(&w, 7, messages, 0, &entry), TAPE_INVALID);
  const tape_message invalid = {0, 0, 0, {payload.data(), SIZE_MAX}};
  ASSERT_EQ(tape_data_append_chunk(&w, 7, &invalid, 1, &entry), TAPE_INVALID);
  ASSERT_EQ(w.offset, 16u);
  ASSERT_EQ(tape_data_append_chunk(&w, 7, messages + 2, 1, &entry), TAPE_OK);
  const tape_bytes_view data = {bytes, w.offset};
  tape_data_writer_close(&w);

  tape_data_reader r;
  tape_chunk chunk;
  bytes[0] ^= 1;
  ASSERT_EQ(tape_data_read_buffer(&meta, data, 256, &r), TAPE_CORRUPTED);
  bytes[0] ^= 1;
  ASSERT_EQ(tape_data_read_buffer(&meta, data, 26, &r), TAPE_OK);
  ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_TOO_LARGE);
  tape_data_reader_close(&r);
  // Unknown topic, count, stored size, raw size, payload size.
  const size_t fields[] = {16, 20, 28, 36, 60};
  for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
    bytes[fields[i]] ^= 1;
    ASSERT_EQ(tape_data_read_buffer(&meta, data, 256, &r), TAPE_OK);
    ASSERT_EQ(tape_data_next(&r, &chunk), TAPE_CORRUPTED);
    tape_data_reader_close(&r);
    bytes[fields[i]] ^= 1;
  }
  Stream s = {bytes, 50, 0};
  ASSERT_EQ(tape_data_write_stream(&meta, writeTwo, &s, &w), TAPE_OK);
  ASSERT_EQ(tape_data_append_chunk(&w, 7, messages, 1, &entry), TAPE_IO_ERROR);
  ASSERT_EQ(w.offset, 16u);
  tape_data_writer_close(&w);
  ASSERT_EQ(tape_data_read_stream(&meta, failRead, nullptr, 256, &r), TAPE_IO_ERROR);
}

INSTANTIATE_TEST_SUITE_P(Compression, DataRoundTrip, testing::Values(7u, 8u, 9u));
