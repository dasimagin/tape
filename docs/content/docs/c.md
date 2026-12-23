---
title: Core
weight: 1
url: /docs/
description: Write timestamped messages with the Tape C core.
---

All SDKs are designed to share a common core and achieve maximum performance.
C was chosen for the core library to meet these goals. The interface
prioritizes ABI stability and flexibility. Although the core is not intended
for direct use, it can be integrated into C applications or used as the
foundation for custom SDKs.

## Common

### Views

Types ending in `_view` borrow an array. The owner keeps the array alive
while the view is in use. Copying a view copies only the pointer and the
element count.

```c
typedef struct {
  const char* data;
  size_t size;
} tape_string_view;

typedef struct {
  const uint8_t* data;
  size_t size;
} tape_bytes_view;
```

For UTF-8 strings, `size` counts bytes. A trailing null byte is optional
and excluded from the count.

### Messages and timelines

Each message carries a payload and two timestamps in nanoseconds.
`publish_ts` marks publication and `source_ts` marks when the source
generated the data.

```c
typedef uint64_t tape_timestamp;

typedef struct {
  tape_timestamp publish_ts;
  tape_timestamp source_ts;
  tape_bytes_view payload;
} tape_message;
```

A query selects one timeline and includes both ends of the time range.

```c
typedef enum : uint8_t {
  TAPE_PUBLISH_TIME = 0,
  TAPE_SOURCE_TIME = 1,
} tape_timeline;

typedef struct {
  tape_timestamp min;
  tape_timestamp max;
} tape_time_range;
```

### Status codes

`tape_status` is an enum with underlying type `uint32_t`.
**Recoverable** indicates whether you can continue using the same writer
or query. After a terminal error, close the affected handle. A failed
open returns no handle. Closing a writer always consumes it.

| Status | Recoverable | Value | Meaning |
| --- | --- | --- | --- |
| `TAPE_OK` | Yes | 0 | The operation succeeded. |
| `TAPE_INVALID` | Depends | 1 | An argument or recording is invalid. |
| `TAPE_TRUNCATED` | No | 2 | Required input bytes are missing. |
| `TAPE_NO_SPACE` | No | 3 | A buffer is too small or a chunk exceeds the configured size limit. |
| `TAPE_OVERFLOW` | Depends | 4 | A value exceeds the supported range. |
| `TAPE_NO_MEMORY` | Depends | 5 | Memory allocation failed. |
| `TAPE_IO_ERROR` | No | 6 | An I/O operation failed. |
| `TAPE_EOF` | Depends | 7 | No more results are available for this operation. |
| `TAPE_ALREADY_EXISTS` | Yes | 8 | The type or topic is already registered. |

During **type or topic registration**, invalid arguments, size overflow
and allocation failures leave the writer usable. You can also correct
an unknown topic ID and retry a write. In `tape_writer_write()`, the same
status codes can also signal a failed chunk commit, which is terminal.
If you cannot tell where a write failed, close the writer.

For a **query**, you can correct a null output pointer and retry.
Errors while reading or decoding the index or a chunk are terminal.
`TAPE_EOF` from `tape_query_next()` ends the query. The reader remains
available for new queries.

### UUID

Each tape has one UUIDv7 shared by all three [file headers](../format/#file-header).
The UUID timestamp is measured in milliseconds since the Unix epoch.

```c
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

[[nodiscard]] tape_status tape_uuid_generate(tape_uuid* const out);

bool tape_uuid_is_valid(const tape_uuid uuid);

[[nodiscard]] tape_status tape_uuid_timestamp_ms(const tape_uuid uuid, uint64_t* const out);
```

### Types and topics

Type and topic IDs are local to a recording.

```c
typedef uint32_t tape_type_id;
typedef uint32_t tape_topic_id;
```

Each [message type](../format/meta/#type-descriptor) is registered once
per tape. Multiple topics can share the same type ID.

```c
typedef struct {
  tape_type_id id;
  tape_string_view name;
  tape_string_view encoding; // defaults to "raw" on write
  tape_bytes_view schema;    // empty if omitted
} tape_type_descriptor;
```

Each topic binds a unique name to a registered type and specifies how
its chunks are compressed. For example, `/imu/front` and `/imu/rear`
can share a type but use different compression settings.

```c
typedef enum : uint16_t {
  TAPE_COMPRESSION_NONE = 0,
  TAPE_COMPRESSION_LZ4 = 1,
  TAPE_COMPRESSION_ZSTD = 2,
} tape_compression;

typedef struct {
  tape_topic_id id;
  tape_string_view name;
  tape_type_id type_id;
  tape_compression compression;
} tape_topic_descriptor;
```

Reusing a topic name or registering the same type name, encoding and
schema bytes again returns `TAPE_ALREADY_EXISTS` and sets the output ID
to the existing topic or type ID.

## Writer

The caller supplies a UUID and a [sink](#sink) for the recording.
The writer copies names, encodings, schemas and payloads before returning.

```c
typedef struct tape_writer tape_writer;

[[nodiscard]] tape_status tape_writer_open(
    const tape_uuid uuid,
    const tape_sink* const sink,
    const tape_writer_options* const options,
    tape_writer** const out);

[[nodiscard]] tape_status tape_writer_add_type(
    tape_writer* const writer,
    const tape_string_view name,
    tape_string_view encoding,
    const tape_bytes_view schema,
    tape_type_id* const id);

[[nodiscard]] tape_status tape_writer_add_topic(
    tape_writer* const writer,
    const tape_string_view name,
    const tape_type_id type_id,
    const tape_compression compression,
    tape_topic_id* const id);

[[nodiscard]] tape_status tape_writer_write(
    tape_writer* const writer,
    const tape_topic_id topic,
    tape_message message);

[[nodiscard]] tape_status tape_writer_flush(tape_writer* const writer);

[[nodiscard]] tape_status tape_writer_close(tape_writer* const writer);
```

`tape_writer_open()` copies the required sink and the optional settings.
Keep the output contexts alive until `tape_writer_close()` returns.
`tape_writer_close()` consumes the writer even if the final flush fails.

### Limits

Chunks and [index segments](../format/meta/#index-segment) have independent
limits. The first limit reached ends the current chunk or segment.
Pass `nullptr` for `options` to use the defaults of 1 MiB per chunk and
256 entries per segment.

```c
typedef struct {
  size_t bytes;
  size_t count;
  uint64_t duration_ns; // publish timeline
} tape_block_limits;

typedef struct {
  tape_block_limits chunk;   // bytes must be positive
  tape_block_limits segment; // all zeros disable index segments
} tape_writer_options;
```

- **`bytes`** limits the total size of uncompressed messages, including
  their headers, or the total size of index entries.
- **`count`** limits the number of messages per chunk or entries per segment.
- **`duration_ns`** limits the span between the earliest and latest
  `publish_ts` values in nanoseconds.

`chunk.bytes` must be positive. Zero disables any other limit.
A topic change ends the current chunk. A single oversized message or
index entry stays intact in its own chunk or segment.

### Example

The example creates a recording directory at the path supplied on the
command line and writes `Hello world` to `/hello`.

{{< example "core/examples/writer.c" "c" >}}

### Sink

A `tape_sink` groups three independent, append-only outputs. The writer
sends type and topic definitions to `meta`, message chunks to `data` and
the location of each committed chunk to `index`.

```c
typedef size_t (*tape_write_fn)(void* const context, const uint8_t* const data, const size_t size);

typedef bool (*tape_flush_fn)(void* const context);

typedef struct {
  void* context;
  tape_write_fn write;
  tape_flush_fn flush; // optional
} tape_output;

typedef struct {
  tape_output meta;
  tape_output index;
  tape_output data;
} tape_sink;
```

Each output starts empty. The writer passes its `context` to both callbacks.

- **`write`** returns the number of bytes written. The writer retries short
  writes. Zero or `SIZE_MAX` signals failure.
- **`flush`** returns `true` on success and `false` on failure.

The caller owns the outputs and closes them after `tape_writer_close()`
returns.

## Reader

Open a complete recording and keep its files unchanged while reading.
The reader loads `meta` and checks the headers of `index` and `data`.
Queries read the index in bounded blocks, skip irrelevant index segments
and fetch matching chunks on demand.

```c
typedef struct tape_reader tape_reader;

typedef struct {
  size_t max_body_size;
} tape_reader_options;

[[nodiscard]] tape_status tape_reader_open(
    const tape_source* const source,
    const tape_reader_options* const options,
    tape_reader** const out);

void tape_reader_close(tape_reader* const reader);
```

The reader copies the [source](#source) and options. Pass `nullptr` for
`options` to use the default limit of 256 MiB. Both the stored and decoded
body of each chunk must fit within `max_body_size`. Close all queries
before closing the reader.

### Source

A `tape_source` groups three inputs with known sizes in bytes.

```c
typedef size_t (*tape_read_fn)(
    void* const context,
    const uint64_t offset,
    uint8_t* const data,
    const size_t size);

typedef struct {
  void* context;
  tape_read_fn read;
  uint64_t size;
} tape_input;

typedef struct {
  tape_input meta;
  tape_input index;
  tape_input data;
} tape_source;
```

Each `read` callback fills up to `size` bytes at the absolute byte offset
and returns the number of bytes copied. The reader retries short reads.
Return zero at EOF or `SIZE_MAX` on error. An unexpected EOF returns
`TAPE_TRUNCATED`. A failed callback returns `TAPE_IO_ERROR`.

The caller owns the inputs and keeps their contexts alive until
`tape_reader_close()` returns. Queries on separate threads may call
the same input concurrently.

### Queries

Create a query with `tape_reader_query()`. Each call to `tape_query_next()`
reads from the source as needed and returns the next matching message in
recording order. The payload remains valid until the next call on that
query or until `tape_query_close()`.
