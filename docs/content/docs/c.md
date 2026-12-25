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

Each message carries a topic ID, a payload and two timestamps in nanoseconds.
`publish_ts` marks publication and `source_ts` marks when the source
generated the data.

```c
typedef uint64_t tape_timestamp;

typedef struct {
  tape_topic_id topic_id;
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
| `TAPE_INVALID` | Depends | 1 | An argument is invalid. |
| `TAPE_CORRUPTED` | No | 2 | The recording is damaged or truncated. |
| `TAPE_TOO_LARGE` | No | 3 | A chunk exceeds the configured size limit. |
| `TAPE_NO_MEMORY` | Depends | 4 | Memory allocation failed. |
| `TAPE_IO_ERROR` | No | 5 | An I/O operation failed. |
| `TAPE_EOF` | Depends | 6 | No more results are available for this operation. |
| `TAPE_ALREADY_EXISTS` | Yes | 7 | The type or topic is already registered. |
| `TAPE_UNSUPPORTED` | No | 8 | The format version is unknown. |

During **type or topic registration**, invalid arguments leave the writer
usable. Close it after `TAPE_NO_MEMORY`. You can also correct an unknown
topic ID and retry a write. In `tape_writer_write()`, `TAPE_INVALID` and
`TAPE_NO_MEMORY` can also signal a failed chunk commit, which is terminal.
If you cannot tell where a write failed, close the writer.

For a **query**, you can correct a null output pointer and retry.
Errors while reading or decoding the index or a chunk are terminal.
`TAPE_EOF` from `tape_query_next()` ends the query. The reader remains
available for new queries.

### UUID

Each tape has one UUIDv7 shared by all three [file headers](../format/#file-header).
Generate it or supply your own. `tape_writer_open()` rejects other UUID versions.
The UUID timestamp is measured in milliseconds since the Unix epoch.

```c
typedef struct {
  uint8_t bytes[16];
} tape_uuid;

[[nodiscard]] tape_status tape_uuid_generate(tape_uuid* const out);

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

Reusing a topic or type name returns `TAPE_ALREADY_EXISTS` and sets the
output ID to the existing topic or type ID.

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
    const tape_string_view encoding,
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
    const tape_message* const message);

[[nodiscard]] tape_status tape_writer_close(tape_writer* const writer);
```

`tape_writer_open()` copies the required sink and the optional settings.
Keep the output contexts alive until `tape_writer_close()` returns.
`tape_writer_close()` consumes the writer even if writing the last chunk fails.

Within a topic, neither timestamp may decrease. Otherwise,
`tape_writer_write()` returns `TAPE_INVALID` and skips the message.
The writer remains usable. Different topics are independent.

### Limits

The first limit reached ends the current chunk.
Pass `nullptr` for `options` to use the default of 1 MiB per chunk.

```c
typedef struct {
  size_t chunk_bytes;
  size_t chunk_messages;
  uint64_t chunk_duration_ns; // publish timeline
} tape_writer_options;
```

- **`chunk_bytes`** limits the total size of uncompressed messages, including
  their headers.
- **`chunk_messages`** limits the number of messages per chunk.
- **`chunk_duration_ns`** limits the span between the earliest and latest
  `publish_ts` values in nanoseconds.

`chunk_bytes` must be positive. Zero disables any other limit.
A single oversized message stays intact in its own chunk.

### Example

The example creates a recording directory at the path supplied on the
command line and writes `Hello world` to `/hello`.

{{< example "core/examples/writer.c" "c" >}}

### Sink

A `tape_sink` groups three independent, append-only outputs. The writer
sends type and topic definitions to `meta`, message chunks to `data` and
the location of each committed chunk to `index`.

```c
typedef int64_t tape_ssize; // byte count or a negative error

typedef tape_ssize (*tape_write_fn)(void* const context, const uint8_t* const data, const size_t size);

typedef struct {
  void* context;
  tape_write_fn write;
} tape_output;

typedef struct {
  tape_output meta;
  tape_output index;
  tape_output data;
} tape_sink;
```

Each output starts empty. The writer passes its `context` to `write`, which
returns the number of bytes written. The writer retries short writes.
Zero or a negative value signals failure.

The caller owns the outputs and closes them after `tape_writer_close()`
returns.

## Reader

Open a complete recording and keep its files unchanged while reading.
The reader loads `meta` and `index` and checks the header of `data`.
Queries fetch matching chunks on demand.

```c
typedef struct tape_reader tape_reader;

typedef struct {
  size_t max_chunk_bytes;
  size_t max_cache_bytes;
} tape_reader_options;

[[nodiscard]] tape_status tape_reader_open(
    const tape_source* const source,
    const tape_reader_options* const options,
    tape_reader** const out);

void tape_reader_close(tape_reader* const reader);
```

The reader copies the [source](#source) and options. Pass `nullptr` for
`options` to use the default limits of 256 MiB. Both the compressed and
uncompressed body of each chunk must fit within `max_chunk_bytes`. Close all
queries before closing the reader.

The reader keeps up to `max_cache_bytes` of uncompressed chunks in memory, so
that queries over the same time do not read them again. Chunks in use by open
queries stay in memory even above the limit. Set it to zero to keep only them.

### Source

A `tape_source` groups three inputs with known sizes in bytes.

```c
typedef tape_ssize (*tape_read_fn)(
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
Return zero at EOF or a negative value on error. An unexpected EOF returns
`TAPE_CORRUPTED`. A failed callback returns `TAPE_IO_ERROR`.

The caller owns the inputs and keeps their contexts alive until
`tape_reader_close()` returns. Use a reader and its queries from one thread
at a time. Open a separate reader for each thread to read in parallel.

### Statistics

Get the time ranges on both timelines and the number of messages without
reading `data`. An empty topic list selects all topics. The ranges are zero
if there are no messages.

```c
typedef struct {
  tape_time_range publish;
  tape_time_range source;
  uint64_t message_count;
} tape_stats;

[[nodiscard]] tape_status tape_reader_stats(
    const tape_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count,
    tape_stats* const out);
```

### Queries

Select messages by topic and time. An empty topic list selects all topics.
Both time bounds are inclusive.

```c
typedef struct {
  const tape_topic_id* topics;
  size_t topic_count;
  tape_timeline timeline;
  tape_time_range time;
} tape_query_options;

[[nodiscard]] tape_status tape_reader_query(
    tape_reader* const reader,
    const tape_query_options* const options,
    tape_query** const out);

[[nodiscard]] tape_status tape_query_next(tape_query* const query, tape_message* const out);

void tape_query_close(tape_query* const query);
```

Each call to `tape_query_next()` reads from the source as needed and
returns the next matching message in time order on the selected timeline.
Messages of one topic with equal timestamps keep their write order.
The payload remains valid until the next call on that query or until
`tape_query_close()`.
