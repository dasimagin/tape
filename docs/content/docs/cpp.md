---
title: C++
weight: 2
description: Write timestamped messages with the Tape C++ SDK.
---

The C++ SDK uses native C++ abstractions for storage.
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

Reusing a topic or type name returns `tape::Status::AlreadyExists`.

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
      const WriterOptions& options = {});

  static Result<Writer> open(
      Sink sink,
      const WriterOptions& options = {});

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

  Result<void> close();
};
```

Within a topic, neither timestamp may decrease. Otherwise, `write()` returns
`tape::Status::Invalid` and skips the message. The writer remains usable.
Different topics are independent.

### Options

Set the recording UUID and chunk limits in `tape::WriterOptions`.
The strictest enabled limit wins. The writer ends the chunk as soon as
it reaches any limit, or before the next message would exceed one.

```cpp
struct WriterOptions {
  std::optional<Uuid> uuid = std::nullopt; // generated if omitted
  size_t chunk_bytes = 1 << 20;
  size_t chunk_messages = 0;
  uint64_t chunk_duration_ns = 0;
};
```

- **`uuid`** identifies the recording and must be a UUIDv7.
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

## Reader

Open a complete recording and keep its files unchanged while reading.

- **Local files:** `tape::Reader::open(path)` opens a directory containing
  `meta`, `index` and `data`.
- **Custom storage:** Pass your own `tape::Source` to `tape::Reader::open()`.

```cpp
class Reader {
public:
  static Result<Reader> open(
      const std::filesystem::path& path,
      const ReaderOptions& options = {});

  static Result<Reader> open(
      Source source,
      const ReaderOptions& options = {});

  Uuid uuid() const;

  std::vector<TopicDescriptor> topics() const;

  std::vector<TypeDescriptor> types() const;

  const TopicStats& stats() const;

  Result<Query> query(const QueryOptions& options = {});
};
```

Use a reader and its queries from one thread at a time. Open a separate
reader for each thread to read in parallel.

### Memory limits

Set memory limits in `tape::ReaderOptions`.

```cpp
struct ReaderOptions {
  size_t max_chunk_bytes = 256 << 20;
  size_t max_cache_bytes = 256 << 20;
};
```

- **`max_chunk_bytes`** limits the size of a single chunk, both compressed
  and uncompressed. Reading a larger chunk returns `tape::Status::TooLarge`.
- **`max_cache_bytes`** limits the uncompressed chunks kept in memory, so
  that queries over the same time do not read them again. Chunks in use by
  open queries stay in memory even above the limit. Set it to zero to keep
  only them.

### Statistics

Get the time ranges on both timelines and the number of messages without
reading `data`.

```cpp
struct TopicStat {
  TimeRange publish;
  TimeRange source;
  uint64_t message_count;
};

class TopicStats {
public:
  const TopicStat& total() const;

  std::optional<TopicStat> topic(const TopicId id) const;
};
```

`total()` covers all topics. `topic()` returns an empty optional if there is
no such topic. The ranges are zero if there are no messages. The reference
from `stats()` remains valid while the reader is alive.

### Queries

Select messages by topic and time. An empty topic list selects all topics.
Both time bounds are inclusive.

```cpp
enum class Timeline {
  Publish = TAPE_PUBLISH_TIME,
  Source = TAPE_SOURCE_TIME,
};

struct QueryOptions {
  std::span<const TopicId> topics = {};
  Timeline timeline = Timeline::Publish;
  TimeRange time = {0, UINT64_MAX};
  bool include_previous = false;
};

struct Message {
  TopicId topic_id;
  Timestamp publish_ts;
  Timestamp source_ts;
  Bytes payload;
};

class Query {
public:
  Result<std::optional<Message>> next();
};
```

Each call to `next()` returns the next matching message in time order on the
selected timeline, or an empty optional at the end of the query. Messages of
one topic with equal timestamps keep their write order. The payload remains
valid until the next call on that query or until the query is destroyed.
A query can outlive its reader.

Set `include_previous` to also get the last message before `time.min` from
each selected topic that has one. Use it to restore the state of all topics at
the start of the range. For example, a map written once at the start of
a recording is returned for any later range.

### Example

The example reads the first message and prints its topic ID and payload size.

{{< example "cpp/examples/reader.cpp" "cpp" >}}

### Source

A source groups three inputs with known sizes in bytes.

```cpp
class Input {
public:
  virtual ~Input() = default;

  [[nodiscard]] virtual Result<size_t> read(
      const uint64_t offset,
      const std::span<uint8_t> buffer) = 0;

  [[nodiscard]] virtual uint64_t size() const = 0;
};

struct Source {
  std::unique_ptr<Input> meta;
  std::unique_ptr<Input> index;
  std::unique_ptr<Input> data;
};
```

Implement `tape::Input` for your storage backend and supply one instance
per file. Each `read()` fills up to `buffer.size()` bytes at the absolute
byte offset and returns the number of bytes copied. The reader retries short
reads. Return zero at EOF. If `read()` returns an error, the reader reports
`tape::Status::IoError`.

The reader owns the inputs and keeps them alive until it and all its queries
are destroyed.
