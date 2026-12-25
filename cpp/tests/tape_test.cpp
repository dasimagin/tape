#include "data/tests/test_tape.h"

#include <tape/tape.h>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>

namespace tape::tests {

static Bytes bytes(const std::string& text) {
  return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

static void writeTestTape(const std::filesystem::path& path, const TestTape& tape) {
  auto writer = Writer::open(path);
  ASSERT_TRUE(writer);

  std::unordered_map<std::string, TypeId> types;
  for (const TestType& type : tape.types) {
    const auto id = writer->addType(type.name, type.encoding, bytes(type.schema));
    ASSERT_TRUE(id);
    types[type.name] = *id;
  }

  std::unordered_map<std::string, TopicId> topics;
  for (const TestTopic& topic : tape.topics) {
    const auto compression = static_cast<Compression>(topic.compression);
    const auto id = writer->addTopic(topic.name, types.at(topic.type), compression);
    ASSERT_TRUE(id);
    topics[topic.name] = *id;
  }

  for (const TestMessage& message : tape.messages) {
    ASSERT_TRUE(writer->write(
        topics.at(message.topic),
        bytes(message.payload),
        message.publish_ts,
        message.source_ts));
  }
  ASSERT_TRUE(writer->close());
}

static void readTestTape(Result<Reader> reader, TestTape& tape) {
  ASSERT_TRUE(reader);
  tape.uuid = reader->uuid();

  std::unordered_map<TypeId, std::string> types;
  for (const TypeDescriptor& type : reader->types()) {
    types[type.id] = type.name;
    const auto schema = type.schema.value_or(std::vector<uint8_t>{});
    tape.types.push_back({type.name, type.encoding, {schema.begin(), schema.end()}});
  }

  std::unordered_map<TopicId, std::string> topics;
  for (const TopicDescriptor& topic : reader->topics()) {
    topics[topic.id] = topic.name;
    const auto compression = static_cast<tape_compression>(topic.compression);
    tape.topics.push_back({topic.name, types.at(topic.type_id), compression});
  }

  auto query = reader->query();
  ASSERT_TRUE(query);
  while (true) {
    const auto message = query->next();
    ASSERT_TRUE(message);
    if (!*message) {
      break;
    }
    const auto& [topic_id, publish_ts, source_ts, payload] = **message;
    tape.messages.push_back(
        {topics.at(topic_id), publish_ts, source_ts, {payload.begin(), payload.end()}});
  }
}

static std::string toJson(const TestTape& tape) { return nlohmann::json(tape).dump(2); }

static void checkReader(const std::string& name) {
  TestTape expected = loadTestTape(name);
  sortMessages(expected);
  TestTape actual;
  readTestTape(Reader::open("data/tests/" + name), actual);
  EXPECT_EQ(toJson(actual), toJson(expected));
}

static void checkWriter(const std::string& name) {
  const auto path = std::filesystem::path(std::getenv("TEST_TMPDIR")) / name;
  TestTape expected = loadTestTape(name);
  writeTestTape(path, expected);
  TestTape actual;
  readTestTape(Reader::open(path), actual);
  expected.uuid = actual.uuid; // the writer generates its own
  sortMessages(expected);
  EXPECT_EQ(toJson(actual), toJson(expected));
}

TEST(Writer, Empty) { checkWriter("empty"); }

TEST(Writer, Basic) { checkWriter("basic"); }

TEST(Writer, Complex) { checkWriter("complex"); }

TEST(Reader, Empty) { checkReader("empty"); }

TEST(Reader, Basic) { checkReader("basic"); }

TEST(Reader, Complex) { checkReader("complex"); }

static void checkStat(const TopicStat& actual, const TopicStat& expected) {
  EXPECT_EQ(actual.publish.min, expected.publish.min);
  EXPECT_EQ(actual.publish.max, expected.publish.max);
  EXPECT_EQ(actual.source.min, expected.source.min);
  EXPECT_EQ(actual.source.max, expected.source.max);
  EXPECT_EQ(actual.message_count, expected.message_count);
}

TEST(Reader, Stats) {
  const auto reader = Reader::open("data/tests/basic");
  ASSERT_TRUE(reader);
  const TopicStats& stats = reader->stats();
  checkStat(stats.total(), {.publish = {1, UINT64_MAX}, .source = {0, 4}, .message_count = 6});

  const auto position = stats.topic(1);
  ASSERT_TRUE(position);
  checkStat(*position, {.publish = {3, 5}, .source = {0, 2}, .message_count = 2});

  EXPECT_FALSE(stats.topic(3));
}

// A file in memory that returns at most 7 bytes per read.
class TestInput final : public Input {
  std::string bytes;

public:
  explicit TestInput(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    bytes.assign(std::istreambuf_iterator<char>(file), {});
  }

  Result<size_t> read(const uint64_t offset, const std::span<uint8_t> buffer) override {
    const size_t size = std::min<size_t>(buffer.size(), 7);
    return bytes.copy(reinterpret_cast<char*>(buffer.data()), size, offset);
  }

  uint64_t size() const override { return bytes.size(); }
};

TEST(Reader, CustomSource) {
  const std::filesystem::path path = "data/tests/complex";
  Source source{
      std::make_unique<TestInput>(path / "meta"),
      std::make_unique<TestInput>(path / "index"),
      std::make_unique<TestInput>(path / "data"),
  };
  TestTape expected = loadTestTape("complex");
  sortMessages(expected);
  TestTape actual;
  readTestTape(Reader::open(std::move(source)), actual);
  EXPECT_EQ(toJson(actual), toJson(expected));
}

} // namespace tape::tests

class TestOutput final : public tape::Output {
  std::string& closed;
  const char id;
  const bool fail;

public:
  TestOutput(std::string& closed, const char id, const bool fail = false)
      : closed(closed), id(id), fail(fail) {}

  tape::Result<void> write(const tape::Bytes) override { return {}; }

  tape::Result<void> close() override {
    closed += id;
    if (fail) {
      return std::unexpected(tape::Status::IoError);
    }
    return {};
  }
};

TEST(Writer, CloseOrder) {
  ASSERT_EQ(tape::Writer::open(tape::Sink{}), std::unexpected(tape::Status::Invalid));
  for (const bool fail : {false, true}) {
    std::string closed;
    tape::Sink sink{
        std::make_unique<TestOutput>(closed, 'm'),
        std::make_unique<TestOutput>(closed, 'i'),
        std::make_unique<TestOutput>(closed, 'd', fail),
    };
    auto writer = tape::Writer::open(std::move(sink));
    ASSERT_TRUE(writer);
    ASSERT_TRUE(closed.empty());
    const auto result = writer->close();
    if (fail) {
      ASSERT_EQ(result, std::unexpected(tape::Status::IoError));
      ASSERT_EQ(closed, "d");
    } else {
      ASSERT_TRUE(result);
      ASSERT_EQ(closed, "dmi");
    }
  }
}

TEST(Tape, RoundTrip) {
  const auto path = std::filesystem::path(std::getenv("TEST_TMPDIR")) / "recording";
  ASSERT_EQ(tape::Reader::open(path), std::unexpected(tape::Status::IoError));
  auto w = tape::Writer::open(path, {.chunk_messages = 1});
  ASSERT_TRUE(w);
  ASSERT_EQ(tape::Writer::open(path), std::unexpected(tape::Status::AlreadyExists));
  const uint8_t schema[] = {1, 2};
  const auto type = w->addType("Sample", "custom", schema);
  ASSERT_TRUE(type);
  ASSERT_EQ(w->addType("Sample", "custom", schema), std::unexpected(tape::Status::AlreadyExists));
  const auto raw = w->addType("Raw");
  ASSERT_TRUE(raw);
  const auto a = w->addTopic("a", *type, tape::Compression::Zstd);
  ASSERT_TRUE(a);
  ASSERT_EQ(w->addTopic("a", *raw), std::unexpected(tape::Status::AlreadyExists));
  const auto b = w->addTopic("b", *type);
  ASSERT_TRUE(b);
  const uint8_t bytes[] = {42, 0, 12};
  ASSERT_TRUE(w->write(*a, bytes, 100, 90));
  ASSERT_TRUE(w->write(*b, {}, 80));
  ASSERT_TRUE(w->close());
  ASSERT_TRUE(w->close());
  ASSERT_EQ(w->write(*b, {}, 80), std::unexpected(tape::Status::Invalid));

  auto r = tape::Reader::open(path);
  ASSERT_TRUE(r);
  uint64_t ms;
  ASSERT_EQ(tape_uuid_timestamp_ms(r->uuid(), &ms), TAPE_OK);
  std::vector<tape::TopicDescriptor> topics;
  std::vector<tape::TypeDescriptor> types;
  {
    const auto metadata = tape::Reader::open(path);
    ASSERT_TRUE(metadata);
    topics = metadata->topics();
    types = metadata->types();
  }
  ASSERT_EQ(topics.size(), 2u);
  ASSERT_EQ(types.size(), 2u);
  ASSERT_EQ(types[0].id, *type);
  ASSERT_EQ(types[0].name, "Sample");
  ASSERT_EQ(types[0].encoding, "custom");
  ASSERT_EQ(types[0].schema, std::vector<uint8_t>({1, 2}));
  ASSERT_EQ(types[1].id, *raw);
  ASSERT_FALSE(types[1].schema);
  ASSERT_EQ(topics[0].id, *a);
  ASSERT_EQ(topics[0].name, "a");
  ASSERT_EQ(topics[1].id, *b);
  ASSERT_EQ(topics[1].name, "b");
  ASSERT_EQ(topics[0].type_id, *type);
  ASSERT_EQ(topics[1].type_id, *type);
  ASSERT_EQ(topics[0].compression, tape::Compression::Zstd);
  ASSERT_EQ(topics[1].compression, tape::Compression::None);
  ASSERT_EQ(r->query({.time = {2, 1}}), std::unexpected(tape::Status::Invalid));
  const tape::TopicId ids[] = {*a};
  auto selected = r->query({.topics = ids, .timeline = tape::Timeline::Source, .time = {90, 90}});
  ASSERT_TRUE(selected);
  const auto match = selected->next();
  ASSERT_TRUE(match);
  ASSERT_TRUE(*match);
  ASSERT_EQ((**match).source_ts, 90u);
  ASSERT_EQ(selected->next(), std::nullopt);

  std::optional<tape::Query> detached;
  {
    auto reader = tape::Reader::open(path);
    ASSERT_TRUE(reader);
    auto query = reader->query();
    ASSERT_TRUE(query);
    detached.emplace(std::move(*query));
  }
  const auto one = detached->next();
  ASSERT_TRUE(one);
  ASSERT_TRUE(*one);
  ASSERT_EQ((**one).topic_id, *b);
  ASSERT_EQ((**one).source_ts, 80u);
  const auto two = detached->next();
  ASSERT_TRUE(two);
  ASSERT_TRUE(*two);
  ASSERT_EQ((**two).publish_ts, 100u);
  ASSERT_EQ((**two).payload[0], 42);
  ASSERT_EQ(detached->next(), std::nullopt);
}
