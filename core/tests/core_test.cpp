#include "data/tests/test_tape.h"

#include <tape/core.h>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

namespace tape::core::tests {

using namespace tape::tests;

// File contents of a recording.
struct Files {
  std::string meta;
  std::string index;
  std::string data;
};

static std::string loadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

static Files loadFiles(const std::string& name) {
  const std::string path = "data/tests/" + name;
  return {loadFile(path + "/meta"), loadFile(path + "/index"), loadFile(path + "/data")};
}

// Bazel keeps these files in bazel-testlogs.
static void saveFiles(const std::string& name, const Files& files) {
  const char* const root = std::getenv("TEST_UNDECLARED_OUTPUTS_DIR");
  if (!root) {
    return;
  }
  const std::filesystem::path path = std::filesystem::path(root) / name;
  std::filesystem::create_directories(path);
  std::ofstream(path / "meta", std::ios::binary) << files.meta;
  std::ofstream(path / "index", std::ios::binary) << files.index;
  std::ofstream(path / "data", std::ios::binary) << files.data;
}

static tape_string_view stringView(const std::string& text) { return {text.data(), text.size()}; }

static tape_bytes_view bytesView(const std::string& text) {
  return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

static tape_ssize append(void* const context, const uint8_t* const data, const size_t size) {
  static_cast<std::string*>(context)->append(reinterpret_cast<const char*>(data), size);
  return static_cast<tape_ssize>(size);
}

static Files writeTestTape(const TestTape& tape) {
  Files files;
  const tape_sink sink = {
      .meta = {&files.meta, append},
      .index = {&files.index, append},
      .data = {&files.data, append},
  };
  // Two messages per chunk give several chunks even in a small recording.
  const tape_writer_options options = {
      .chunk_bytes = 1 << 20,
      .chunk_messages = 2,
      .chunk_duration_ns = 0,
  };
  tape_writer* writer = nullptr;
  EXPECT_EQ(tape_writer_open(tape.uuid, &sink, &options, &writer), TAPE_OK);

  std::unordered_map<std::string, tape_type_id> types;
  for (const TestType& type : tape.types) {
    const tape_status status = tape_writer_add_type(
        writer,
        stringView(type.name),
        stringView(type.encoding),
        bytesView(type.schema),
        &types[type.name]);
    EXPECT_EQ(status, TAPE_OK);
  }

  std::unordered_map<std::string, tape_topic_id> topics;
  for (const TestTopic& topic : tape.topics) {
    const tape_status status = tape_writer_add_topic(
        writer,
        stringView(topic.name),
        types.at(topic.type),
        topic.compression,
        &topics[topic.name]);
    EXPECT_EQ(status, TAPE_OK);
  }

  for (const TestMessage& message : tape.messages) {
    const tape_message raw = {
        .topic_id = topics.at(message.topic),
        .publish_ts = message.publish_ts,
        .source_ts = message.source_ts,
        .payload = bytesView(message.payload),
    };
    EXPECT_EQ(tape_writer_write(writer, &raw), TAPE_OK);
  }
  EXPECT_EQ(tape_writer_close(writer), TAPE_OK);
  return files;
}

static void checkWriter(const std::string& name) {
  const Files expected = loadFiles(name);
  const Files actual = writeTestTape(loadTestTape(name));
  EXPECT_EQ(actual.meta, expected.meta);
  EXPECT_EQ(actual.index, expected.index);
  EXPECT_EQ(actual.data, expected.data);
  if (testing::Test::HasFailure()) {
    saveFiles(name, actual);
  }
}

static std::string toString(const tape_string_view view) { return {view.data, view.size}; }

static std::string toString(const tape_bytes_view view) {
  return {reinterpret_cast<const char*>(view.data), view.size};
}

static tape_ssize readAt(
    void* const context,
    const uint64_t offset,
    uint8_t* const data,
    const size_t size) {
  const std::string& file = *static_cast<const std::string*>(context);
  return static_cast<tape_ssize>(file.copy(reinterpret_cast<char*>(data), size, offset));
}

// The files must outlive the reader.
static tape_reader* openReader(Files& files) {
  const tape_source source = {
      .meta = {&files.meta, readAt, files.meta.size()},
      .index = {&files.index, readAt, files.index.size()},
      .data = {&files.data, readAt, files.data.size()},
  };
  tape_reader* reader = nullptr;
  EXPECT_EQ(tape_reader_open(&source, nullptr, &reader), TAPE_OK);
  return reader;
}

static TestTape readTestTape(Files files) {
  tape_reader* const reader = openReader(files);

  TestTape tape;
  tape.uuid = tape_reader_uuid(reader);

  std::unordered_map<tape_type_id, std::string> types;
  const tape_type_view type_view = tape_reader_types(reader);
  for (size_t i = 0; i < type_view.size; ++i) {
    const tape_type_descriptor& type = type_view.data[i];
    types[type.id] = toString(type.name);
    tape.types.push_back({types[type.id], toString(type.encoding), toString(type.schema)});
  }

  std::unordered_map<tape_topic_id, std::string> topics;
  const tape_topic_view topic_view = tape_reader_topics(reader);
  for (size_t i = 0; i < topic_view.size; ++i) {
    const tape_topic_descriptor& topic = topic_view.data[i];
    topics[topic.id] = toString(topic.name);
    tape.topics.push_back({topics[topic.id], types.at(topic.type_id), topic.compression});
  }

  const tape_query_options options = {
      .topics = nullptr,
      .topic_count = 0,
      .timeline = TAPE_PUBLISH_TIME,
      .time = {0, UINT64_MAX},
  };
  tape_query* query = nullptr;
  EXPECT_EQ(tape_reader_query(reader, &options, &query), TAPE_OK);

  tape_message message;
  tape_status status = tape_query_next(query, &message);
  while (status == TAPE_OK) {
    tape.messages.push_back(
        {
            topics.at(message.topic_id),
            message.publish_ts,
            message.source_ts,
            toString(message.payload),
        });
    status = tape_query_next(query, &message);
  }
  EXPECT_EQ(status, TAPE_EOF);

  tape_query_close(query);
  tape_reader_close(reader);
  return tape;
}

static std::string toJson(const TestTape& tape) { return nlohmann::json(tape).dump(2); }

static void checkReader(const std::string& name) {
  TestTape expected = loadTestTape(name);
  sortMessages(expected);
  const TestTape actual = readTestTape(loadFiles(name));
  EXPECT_EQ(toJson(actual), toJson(expected));
}

TEST(Writer, Empty) { checkWriter("empty"); }

TEST(Writer, Basic) { checkWriter("basic"); }

TEST(Writer, Complex) { checkWriter("complex"); }

TEST(Reader, Empty) { checkReader("empty"); }

TEST(Reader, Basic) { checkReader("basic"); }

TEST(Reader, Complex) { checkReader("complex"); }

static void checkStats(
    const std::string& name,
    const std::vector<tape_topic_id>& topics,
    const tape_stats& expected) {
  Files files = loadFiles(name);
  tape_reader* const reader = openReader(files);
  tape_stats actual;
  EXPECT_EQ(tape_reader_stats(reader, topics.data(), topics.size(), &actual), TAPE_OK);
  EXPECT_EQ(actual.publish.min, expected.publish.min);
  EXPECT_EQ(actual.publish.max, expected.publish.max);
  EXPECT_EQ(actual.source.min, expected.source.min);
  EXPECT_EQ(actual.source.max, expected.source.max);
  EXPECT_EQ(actual.message_count, expected.message_count);
  tape_reader_close(reader);
}

TEST(Stats, Empty) { checkStats("empty", {}, {}); }

TEST(Stats, AllTopics) {
  checkStats("basic", {}, {.publish = {1, UINT64_MAX}, .source = {0, 4}, .message_count = 6});
}

TEST(Stats, OneTopic) {
  checkStats("basic", {1}, {.publish = {3, 5}, .source = {0, 2}, .message_count = 2});
}

// Query the basic sample. Publish times are unique there and identify the messages.
static void checkQuery(
    const std::vector<tape_topic_id>& topics,
    const tape_timeline timeline,
    const tape_time_range time,
    const std::vector<uint64_t>& expected) {
  Files files = loadFiles("basic");
  tape_reader* const reader = openReader(files);
  const tape_query_options options = {
      .topics = topics.data(),
      .topic_count = topics.size(),
      .timeline = timeline,
      .time = time,
  };
  tape_query* query = nullptr;
  EXPECT_EQ(tape_reader_query(reader, &options, &query), TAPE_OK);

  std::vector<uint64_t> actual;
  tape_message message;
  tape_status status = tape_query_next(query, &message);
  while (status == TAPE_OK) {
    actual.push_back(message.publish_ts);
    status = tape_query_next(query, &message);
  }
  EXPECT_EQ(status, TAPE_EOF);
  EXPECT_EQ(actual, expected);

  tape_query_close(query);
  tape_reader_close(reader);
}

TEST(Query, SortByPublishTime) {
  checkQuery({}, TAPE_PUBLISH_TIME, {0, UINT64_MAX}, {1, 2, 3, 4, 5, UINT64_MAX});
}

// The first two messages of the log have equal source times.
TEST(Query, SortBySourceTime) {
  checkQuery({}, TAPE_SOURCE_TIME, {0, UINT64_MAX}, {3, 4, 5, 1, 2, UINT64_MAX});
}

TEST(Query, FilterByTime) { checkQuery({}, TAPE_PUBLISH_TIME, {2, 4}, {2, 3, 4}); }

TEST(Query, FilterByTopic) {
  checkQuery({0, 2}, TAPE_PUBLISH_TIME, {0, UINT64_MAX}, {1, 2, 4, UINT64_MAX});
}

} // namespace tape::core::tests
