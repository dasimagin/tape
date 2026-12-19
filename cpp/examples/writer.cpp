#include <tape/writer.h>

int main(const int argc, char** const argv) {
  if (argc != 2) {
    return 1;
  }
  auto writer = tape::Writer::open(argv[1]);
  if (!writer) {
    return 1;
  }

  // Register the type once and reuse its ID across topics.
  const auto type = writer->addType("text/plain");
  if (!type) {
    return 1;
  }
  const auto topic = writer->addTopic("/hello", *type);
  if (!topic) {
    return 1;
  }

  const uint8_t text[] = "Hello world";
  const tape::Bytes payload{text, sizeof text - 1};

  // Sample at 100 Hz and publish each message 1 ms later.
  for (uint8_t i = 0; i < 100; ++i) {
    const tape::Timestamp source_ts = i * 10'000'000;
    const tape::Timestamp publish_ts = source_ts + 1'000'000;
    if (!writer->write(*topic, payload, publish_ts, source_ts)) {
      return 1;
    }
  }

  // Close explicitly to catch errors while flushing the last chunk.
  return writer->close() ? 0 : 1;
}
