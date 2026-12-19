#include <tape/tape.h>

int main(int argc, char **argv) {
  if (argc != 2) {
    return 1;
  }
  auto writer = tape::Writer::create(argv[1]);
  if (!writer) {
    return 1;
  }
  auto type = writer->addType("Imu");
  if (!type) {
    return 1;
  }
  auto imu = writer->addTopic("/imu", *type, tape::Compression::Lz4);
  const uint8_t payload[] = {1, 2, 3};
  if (!imu || !writer->write(*imu, payload, 100, 95) || !writer->close()) {
    return 1;
  }

  auto reader = tape::Reader::open(argv[1]);
  if (!reader) {
    return 1;
  }
  auto query = reader->query();
  if (!query) {
    return 1;
  }
  auto message = query->next();
  if (!message || !*message) {
    return 1;
  }
  std::printf("/imu: %zu bytes\n", (**message).payload.size());
}
