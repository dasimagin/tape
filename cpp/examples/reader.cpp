#include <tape/reader.h>

#include <cstdio>

int main(const int argc, char** const argv) {
  if (argc != 2) {
    return 1;
  }
  const auto reader = tape::Reader::open(argv[1]);
  if (!reader) {
    return 1;
  }

  // Query all topics and inspect the first message.
  auto query = reader->query();
  if (!query) {
    return 1;
  }
  const auto message = query->next();
  if (!message || !*message) {
    return 1;
  }
  std::printf("Topic %u: %zu bytes\n", (**message).topic_id, (**message).payload.size());
}
