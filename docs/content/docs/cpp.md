---
title: C++
weight: 2
description: Write timestamped messages with the Tape C++ SDK.
---

The C++ SDK uses native C++ abstractions for storage and concurrency.
It deliberately avoids exceptions for performance and greater control
over error handling, using `std::expected` instead.

## Common

Before writing a message, register its type once per tape. Multiple
topics can share the same type.

```cpp
struct TypeDescriptor {
  TypeId id;
  std::string name;
  std::string encoding = "raw";
  std::optional<std::vector<uint8_t>> schema = std::nullopt;
};
```

Next, associate the type with a unique topic name and choose how to
compress its chunks. For example, `/imu/front` and `/imu/rear` can share
a type but use different compression settings.

```cpp
enum class Compression : uint16_t {
  None = TAPE_COMPRESSION_NONE,
  Lz4 = TAPE_COMPRESSION_LZ4,
  Zstd = TAPE_COMPRESSION_ZSTD,
};

struct TopicDescriptor {
  TopicId id;
  std::string name;
  TypeId type_id;
  Compression compression = Compression::None;
};
```

Reusing a topic name or registering the same type name, encoding and
schema bytes again returns `tape::Status::AlreadyExists`.

## Writer

Choose where to store the tape when you open the writer. The same
`write()` calls work with any storage backend.

- **Local files:** `tape::Writer::open(path)` creates a directory containing
  `meta`, `index` and `data`. If the directory exists, it returns
  `tape::Status::AlreadyExists`.
- **HTTP and S3:** Coming soon.
- **Custom storage:** Pass your own `tape::Sink` to `tape::Writer::open()`.

```cpp
class Writer {
public:
  static Result<Writer> open(
      const std::filesystem::path& path,
      const WriterOptions& options = default_writer_options);

  static Result<Writer> open(
      Sink sink,
      const WriterOptions& options = default_writer_options);

  Result<TypeId> addType(
      const std::string_view name,
      const std::string_view encoding = "raw",
      const Bytes schema = {});

  Result<TopicId> addTopic(
      const std::string_view name,
      const TypeId type,
      const Compression compression = Compression::None);

  Result<void> write(const TopicId topic, const Bytes payload, const Timestamp publish_ts);

  Result<void> write(
      const TopicId topic,
      const Bytes payload,
      const Timestamp publish_ts,
      const Timestamp source_ts);

  Result<void> flush();

  Result<void> close();
};
```

### Limits

Set chunk limits in `tape::WriterOptions`.
The strictest enabled limit wins. The writer ends the chunk as soon as
it reaches any limit, or before the next message would exceed one.

- **`chunk_bytes`** limits the size of uncompressed messages including
  their headers in a chunk.
- **`chunk_messages`** limits the number of messages per chunk.
- **`chunk_duration_ns`** limits the span between the earliest and latest
  `publish_ts` values in a chunk, in nanoseconds.

`chunk_bytes` must be positive. Zero disables any other limit.
A single oversized message stays intact in its own chunk.

### Example

The example writes `Hello world` to `/hello` 100 times at 100 Hz.
Both timestamps are in nanoseconds. Omit `source_ts` to use `publish_ts`
for both.

{{< example "cpp/examples/writer.cpp" "cpp" >}}

### Sink

A sink groups three independent, append-only outputs. The writer sends
type and topic definitions to `meta`, message chunks to `data` and the
location of each committed chunk to `index`.

```cpp
class Output {
public:
  virtual ~Output() = default;

  [[nodiscard]] virtual Result<void> write(const Bytes bytes) = 0;

  [[nodiscard]] virtual Result<void> flush() = 0;

  [[nodiscard]] virtual Result<void> close() = 0;
};

struct Sink {
  std::unique_ptr<Output> meta;
  std::unique_ptr<Output> index;
  std::unique_ptr<Output> data;
};
```

Implement `tape::Output` for your storage backend and supply one instance
per stream. Each `write()` must consume the entire buffer or return an
error.
