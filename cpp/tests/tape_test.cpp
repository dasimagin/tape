#include <tape/tape.h>

#include <cstdlib>
#include <string>

#define CHECK(expr)                                                                                \
  do {                                                                                             \
    if (!(expr)) {                                                                                 \
      std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr);                                      \
      std::abort();                                                                                \
    }                                                                                              \
  } while (false)

int main() {
  auto path = std::filesystem::path(std::getenv("TEST_TMPDIR")) / "recording";
  CHECK(tape::Reader::open(path) == std::unexpected(tape::Status::IoError));
  auto w = tape::Writer::create(path);
  CHECK(w);
  CHECK(tape::Writer::create(path) == std::unexpected(tape::Status::AlreadyExists));
  const uint8_t schema[] = {1, 2};
  auto type = w->addType("Sample", "custom", schema);
  CHECK(type);
  CHECK(w->addType("Sample", "custom", schema) == std::unexpected(tape::Status::AlreadyExists));
  auto a = w->addTopic("a", *type, tape::Compression::Zstd);
  auto b = w->addTopic("b", *type);
  CHECK(a && b);
  const uint8_t bytes[] = {42, 0, 12};
  CHECK(w->write(*a, bytes, 100, 90));
  CHECK(w->flush());
  auto first = tape::Reader::open(path);
  CHECK(first && !first->finished());
  CHECK(w->write(*b, {}, 80));
  CHECK(w->close());
  CHECK(w->close());
  CHECK(w->flush() == std::unexpected(tape::Status::Invalid));

  auto q = first->query();
  CHECK(q);
  auto m = q->next();
  CHECK(m && *m && (**m).topic_id == *a && (**m).payload[0] == 42);
  CHECK(q->next() == std::nullopt);
  CHECK(!first->finished());

  auto r = tape::Reader::open(path);
  CHECK(r && r->finished() && tape_uuid_is_valid(r->uuid()));
  CHECK(r->topics().size() == 2 && r->types().size() == 1);
  CHECK(r->types()[0].schema.size == 2);
  CHECK(r->query({.time = {2, 1}}) == std::unexpected(tape::Status::Invalid));
  auto none = r->query({.topics = std::span<const tape::TopicId>{}});
  CHECK(none && none->next() == std::nullopt);
  const tape::TopicId ids[] = {*a};
  auto selected = r->query({.topics = ids, .timeline = tape::Timeline::Source, .time = {90, 90}});
  CHECK(selected);
  auto match = selected->next();
  CHECK(match && *match && (**match).source_ts == 90);
  CHECK(selected->next() == std::nullopt);

  auto detached = [&]() {
    auto reader = tape::Reader::open(path);
    CHECK(reader);
    return reader->query();
  }();
  CHECK(detached);
  auto one = detached->next();
  CHECK(one && *one && (**one).publish_ts == 100);
  auto two = detached->next();
  CHECK(two && *two && (**two).topic_id == *b && (**two).source_ts == 80);
  CHECK(detached->next() == std::nullopt);
}
