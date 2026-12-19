#include <tape/tape.h>

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <utility>

class TestOutput final : public tape::Output {
  std::string& closed;
  const char id;
  const bool fail;

public:
  TestOutput(std::string& closed, const char id, const bool fail = false)
      : closed(closed), id(id), fail(fail) {}

  tape::Result<void> write(const tape::Bytes) override { return {}; }

  tape::Result<void> flush() override { return {}; }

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
    ASSERT_TRUE(writer->flush());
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
  auto w = tape::Writer::open(path);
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
  ASSERT_TRUE(w->flush());
  const auto first = tape::Reader::open(path);
  ASSERT_TRUE(first);
  ASSERT_FALSE(first->finished());
  ASSERT_TRUE(w->write(*b, {}, 80));
  ASSERT_TRUE(w->close());
  ASSERT_TRUE(w->close());
  ASSERT_EQ(w->flush(), std::unexpected(tape::Status::Invalid));

  auto q = first->query();
  ASSERT_TRUE(q);
  const auto m = q->next();
  ASSERT_TRUE(m);
  ASSERT_TRUE(*m);
  ASSERT_EQ((**m).topic_id, *a);
  ASSERT_EQ((**m).payload[0], 42);
  ASSERT_EQ(q->next(), std::nullopt);
  ASSERT_FALSE(first->finished());

  const auto r = tape::Reader::open(path);
  ASSERT_TRUE(r);
  ASSERT_TRUE(r->finished());
  ASSERT_TRUE(tape_uuid_is_valid(r->uuid()));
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
  auto none = r->query({.topics = std::span<const tape::TopicId>{}});
  ASSERT_TRUE(none);
  ASSERT_EQ(none->next(), std::nullopt);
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
    const auto reader = tape::Reader::open(path);
    ASSERT_TRUE(reader);
    auto query = reader->query();
    ASSERT_TRUE(query);
    detached.emplace(std::move(*query));
  }
  const auto one = detached->next();
  ASSERT_TRUE(one);
  ASSERT_TRUE(*one);
  ASSERT_EQ((**one).publish_ts, 100u);
  const auto two = detached->next();
  ASSERT_TRUE(two);
  ASSERT_TRUE(*two);
  ASSERT_EQ((**two).topic_id, *b);
  ASSERT_EQ((**two).source_ts, 80u);
  ASSERT_EQ(detached->next(), std::nullopt);
}
