#include "core/src/index.h"
#include "core/src/index_file.h"

#include "core/tests/test_helpers.h"

static const tape_chunk_descriptor chunks[] = {
    {7, 16, 512, {100, 119}, {80, 110}, 20},
    {8, 528, 8192, {115, 115}, {0, UINT64_MAX}, 1},
    {7, 8720, 512, {120, 139}, {95, 125}, 20},
};

static void sameChunk(const tape_chunk_descriptor a, const tape_chunk_descriptor b) {
  ASSERT_EQ(a.topic_id, b.topic_id);
  ASSERT_EQ(a.offset, b.offset);
  ASSERT_EQ(a.length, b.length);
  ASSERT_EQ(a.publish.min, b.publish.min);
  ASSERT_EQ(a.publish.max, b.publish.max);
  ASSERT_EQ(a.source.min, b.source.min);
  ASSERT_EQ(a.source.max, b.source.max);
  ASSERT_EQ(a.message_count, b.message_count);
}

TEST(Index, WireFormat) {
  // Independent fixture for chunk A.
  const uint8_t expected[] = {
      7,   0, 0, 0, 16,  0, 0, 0, 0,   0, 0, 0, 0,  2, 0, 0, 0,  0, 0, 0,
      100, 0, 0, 0, 0,   0, 0, 0, 119, 0, 0, 0, 0,  0, 0, 0, 80, 0, 0, 0,
      0,   0, 0, 0, 110, 0, 0, 0, 0,   0, 0, 0, 20, 0, 0, 0, 0,  0, 0, 0,
  };
  uint8_t bytes[60];
  ASSERT_EQ(sizeof expected, TAPE_INDEX_ENTRY_SIZE);
  ASSERT_EQ(tape_index_encode_entry(chunks, bytes, 59), TAPE_NO_SPACE);
  ASSERT_EQ(tape_index_encode_entry(chunks, bytes, 60), TAPE_OK);
  ASSERT_EQ(memcmp(bytes, expected, sizeof expected), 0);
  tape_chunk_descriptor out;
  ASSERT_EQ(tape_index_decode_entry(tape_bytes_view{bytes, 60}, &out), TAPE_OK);
  sameChunk(out, chunks[0]);
  for (size_t i = 0; i < sizeof bytes; ++i) {
    ASSERT_EQ(tape_index_decode_entry(tape_bytes_view{bytes, i}, &out), TAPE_TRUNCATED);
  }
  const tape_chunk_descriptor large = {
      UINT32_MAX,
      1ULL << 40,
      1ULL << 32,
      {10, UINT64_MAX},
      {0, 0},
      1ULL << 35,
  };
  ASSERT_EQ(tape_index_encode_entry(&large, bytes, 60), TAPE_OK);
  ASSERT_EQ(tape_index_decode_entry(tape_bytes_view{bytes, 60}, &out), TAPE_OK);
  sameChunk(out, large);
}

static void checkReader(tape_index_reader* const reader, Stream* const s) {
  ASSERT_EQ(memcmp(reader->uuid.bytes, uuid.bytes, 16), 0);
  if (s) {
    ASSERT_EQ(s->pos, 16u);
  }
  tape_chunk_descriptor out;
  for (size_t i = 0; i < 3; ++i) {
    ASSERT_EQ(tape_index_next(reader, &out), TAPE_OK);
    sameChunk(out, chunks[i]);
    if (s) {
      ASSERT_EQ(s->pos, 16 + 60 * (i + 1));
    }
  }
  ASSERT_EQ(tape_index_next(reader, &out), TAPE_EOF);
  ASSERT_EQ(tape_index_next(reader, &out), TAPE_EOF);
}

TEST(Index, RoundTrip) {
  const tape_index index = {uuid, chunks, 3};
  size_t size, written;
  ASSERT_EQ(tape_index_encoded_size(&index, &size), TAPE_OK);
  ASSERT_EQ(size, 196u);
  uint8_t storage[197], streamed[196];
  uint8_t* const bytes = storage + 1;
  memset(bytes, 0xaa, size);
  ASSERT_EQ(tape_index_write_buffer(&index, bytes, size - 1, &written), TAPE_NO_SPACE);
  ASSERT_EQ(written, 0u);
  for (size_t i = 0; i < size; ++i) {
    ASSERT_EQ(bytes[i], 0xaa);
  }
  ASSERT_EQ(tape_index_write_buffer(&index, bytes, size, &written), TAPE_OK);
  ASSERT_EQ(written, size);
  tape_index_reader reader;
  ASSERT_EQ(tape_index_read_buffer(tape_bytes_view{bytes, size}, &reader), TAPE_OK);
  checkReader(&reader, nullptr);
  tape_chunk_descriptor out;
  ASSERT_EQ(tape_index_decode_entry(tape_bytes_view{bytes + 136, 60}, &out), TAPE_OK);
  sameChunk(out, chunks[2]);

  Stream s = {streamed, size, 0};
  ASSERT_EQ(tape_index_write_stream(&index, writeTwo, &s), TAPE_OK);
  ASSERT_EQ(s.pos, size);
  ASSERT_EQ(memcmp(bytes, streamed, size), 0);
  ASSERT_EQ(tape_index_append_entry(chunks, writeTwo, &s), TAPE_IO_ERROR);
  s.pos = 0;
  ASSERT_EQ(tape_index_read_stream(readOne, &s, &reader), TAPE_OK);
  checkReader(&reader, &s);

  FILE* const file = tmpfile();
  ASSERT_TRUE(file);
  const tape_index header = {uuid, nullptr, 0};
  ASSERT_EQ(tape_index_write_file(&header, file), TAPE_OK);
  for (size_t i = 0; i < 3; ++i) {
    ASSERT_EQ(tape_index_append_entry_file(&chunks[i], file), TAPE_OK);
  }
  ASSERT_EQ(fseek(file, 0, SEEK_SET), 0);
  ASSERT_EQ(tape_index_read_file(file, &reader), TAPE_OK);
  checkReader(&reader, nullptr);
  ASSERT_EQ(fseek(file, 136, SEEK_SET), 0);
  ASSERT_EQ(tape_index_read_entry_file(file, &out), TAPE_OK);
  sameChunk(out, chunks[2]);
  ASSERT_EQ(tape_index_read_entry_file(file, &out), TAPE_EOF);
  ASSERT_EQ(fclose(file), 0);
}

TEST(Index, Timelines) {
  const tape_time_range point = {100, 100};
  for (size_t i = 0; i < 3; ++i) {
    ASSERT_EQ(tape_index_matches(&chunks[i], 7, TAPE_PUBLISH_TIME, point), (i == 0));
    ASSERT_EQ(tape_index_matches(&chunks[i], 7, TAPE_SOURCE_TIME, point), (i != 1));
  }
  ASSERT_TRUE(tape_index_matches(&chunks[1], 8, TAPE_SOURCE_TIME, point));
  const tape_time_range boundary = {119, 120};
  ASSERT_TRUE(tape_index_matches(&chunks[0], 7, TAPE_PUBLISH_TIME, boundary));
  ASSERT_TRUE(tape_index_matches(&chunks[2], 7, TAPE_PUBLISH_TIME, boundary));
}

static void checkTail(
    uint8_t* const bytes,
    const size_t size,
    const size_t count,
    const tape_status strict,
    const tape_status prefix) {
  for (unsigned mode = 0; mode < 4; ++mode) {
    tape_index_reader reader;
    Stream s = {bytes, size, 0};
    tape_status status = mode & 1 ? tape_index_read_stream(readOne, &s, &reader)
                                  : tape_index_read_buffer(tape_bytes_view{bytes, size}, &reader);
    if (size < 16) {
      ASSERT_EQ(status, TAPE_TRUNCATED);
      continue;
    }
    ASSERT_EQ(status, TAPE_OK);
    tape_chunk_descriptor out;
    for (size_t i = 0; i <= count; ++i) {
      status = mode & 2 ? tape_index_next_prefix(&reader, &out) : tape_index_next(&reader, &out);
      if (i == count) {
        ASSERT_EQ(status, (mode & 2 ? prefix : strict));
      } else {
        ASSERT_EQ(status, TAPE_OK);
        sameChunk(out, chunks[i]);
      }
    }
  }
}

TEST(Index, InterruptedWrite) {
  uint8_t bytes[196];
  size_t size;
  const tape_index index = {uuid, chunks, 3};
  ASSERT_EQ(tape_index_write_buffer(&index, bytes, sizeof bytes, &size), TAPE_OK);
  for (size_t n = 0; n <= size; ++n) {
    const size_t payload = n < 16 ? 0 : n - 16;
    checkTail(bytes, n, payload / 60, payload % 60 ? TAPE_TRUNCATED : TAPE_EOF, TAPE_EOF);
  }
  memset(bytes + 136 + 12, 0, 8); // zero chunk length
  checkTail(bytes, size, 2, TAPE_INVALID, TAPE_INVALID);
  ASSERT_EQ(tape_index_encode_entry(chunks, bytes + 76, 60), TAPE_OK);
  checkTail(bytes, size, 1, TAPE_INVALID, TAPE_INVALID);
}

TEST(Index, InvalidInput) {
  tape_index_reader reader;
  ASSERT_EQ(tape_index_read_stream(failRead, nullptr, &reader), TAPE_IO_ERROR);
  ASSERT_EQ(tape_index_read_file(nullptr, &reader), TAPE_INVALID);
  uint8_t bytes[196] = {};
  ASSERT_EQ(tape_index_read_buffer(tape_bytes_view{bytes, sizeof bytes}, &reader), TAPE_INVALID);
  tape_chunk_descriptor bad[] = {chunks[0], chunks[0]};
  tape_index index = {uuid, bad, 2};
  Stream s = {bytes, sizeof bytes, 0};
  ASSERT_EQ(tape_index_write_stream(&index, writeTwo, &s), TAPE_INVALID);
  ASSERT_EQ(s.pos, 0u);
  size_t size;
  index.entry_count = SIZE_MAX;
  ASSERT_EQ(tape_index_encoded_size(&index, &size), TAPE_OVERFLOW);
  bad[0].offset = UINT64_MAX;
  ASSERT_EQ(tape_index_append_entry(bad, writeTwo, &s), TAPE_INVALID);
  bad[0].offset = 15;
  ASSERT_EQ(tape_index_append_entry(bad, writeTwo, &s), TAPE_INVALID);
  bad[0] = chunks[0];
  bad[0].publish.min = 120;
  ASSERT_EQ(tape_index_append_entry(bad, writeTwo, &s), TAPE_INVALID);
  bad[0] = chunks[0];
  bad[0].length = 0;
  ASSERT_EQ(tape_index_append_entry(bad, writeTwo, &s), TAPE_INVALID);
  ASSERT_EQ(s.pos, 0u);
}
