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
| `TAPE_NEED_CHUNK` | Yes | 9 | The query needs a chunk of `data` to continue. |

During **type or topic registration**, invalid arguments leave the writer
usable. Close it after `TAPE_NO_MEMORY`. You can also correct an unknown
topic ID and retry a write. In `tape_writer_write()`, `TAPE_INVALID` and
`TAPE_NO_MEMORY` can also signal a failed chunk commit, which is terminal.
If you cannot tell where a write failed, close the writer.

For a **query**, you can correct a null output pointer and retry.
Errors while decoding a chunk are terminal. `TAPE_EOF` from
`tape_query_next()` ends the query. You can still open new queries.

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

The core does not read files itself. Read them and pass their contents to
the core in this order:

1. Check the [headers](#file-header) of all three files.
2. Pass `meta` to a [meta reader](#meta-reader).
3. Pass `index` to an [index reader](#index-reader).
4. Open [queries](#queries) and pass them the chunks of `data` they need.

Open a complete recording and keep its files unchanged while reading.

### File header

Each file starts with a [header](../format/#file-header) of
`TAPE_HEADER_SIZE` bytes. Read the headers first to check that all three
files belong to the same recording.

```c
constexpr size_t TAPE_HEADER_SIZE = 32;

typedef enum : uint8_t {
  TAPE_FILE_META = 0,
  TAPE_FILE_INDEX = 1,
  TAPE_FILE_DATA = 2,
} tape_file_type;

typedef struct {
  tape_file_type type;
  uint32_t version;
  tape_uuid uuid;
} tape_header;

[[nodiscard]] tape_status tape_header_read(const tape_bytes_view bytes, tape_header* const out);

bool tape_header_match(const tape_header a, const tape_header b);
```

`tape_header_read()` returns `TAPE_CORRUPTED` if the bytes are not a tape
header and `TAPE_UNSUPPORTED` if the version is unknown.
`tape_header_match()` compares the versions and UUIDs and ignores the types.

### Meta reader

A `tape_meta_reader` parses the contents of `meta`.

```c
typedef struct tape_meta_reader tape_meta_reader;

[[nodiscard]] tape_status tape_meta_reader_open(tape_meta_reader** const out);

[[nodiscard]] tape_status tape_meta_reader_push(
    tape_meta_reader* const reader,
    const tape_bytes_view bytes);

[[nodiscard]] tape_status tape_meta_reader_finish(tape_meta_reader* const reader);

tape_topic_view tape_meta_reader_topics(const tape_meta_reader* const reader);

tape_type_view tape_meta_reader_types(const tape_meta_reader* const reader);

void tape_meta_reader_close(tape_meta_reader* const reader);
```

1. Push the file contents after the header in order, in parts of any size.
   The reader copies what it needs, so you can reuse the buffer.
2. Finish after the last part. A truncated file returns `TAPE_CORRUPTED`.
3. Get the topics and types. They remain valid until you close the reader.

All errors are terminal. Close the reader after an error.

### Index reader

A `tape_index_reader` parses the contents of `index` in the same way.
Read `meta` first.

```c
typedef struct tape_index_reader tape_index_reader;

[[nodiscard]] tape_status tape_index_reader_open(
    const size_t topic_count,
    tape_index_reader** const out);

[[nodiscard]] tape_status tape_index_reader_push(
    tape_index_reader* const reader,
    const tape_bytes_view bytes);

[[nodiscard]] tape_status tape_index_reader_finish(tape_index_reader* const reader);

void tape_index_reader_close(tape_index_reader* const reader);
```

1. Open the reader with the number of topics in `meta`.
2. Push the file contents after the header in order, in parts of any size.
   The reader copies what it needs, so you can reuse the buffer.
3. Finish after the last part. A truncated file returns `TAPE_CORRUPTED`.

```c
uint8_t buffer[64 * 1024];
size_t size;
while ((size = fread(buffer, 1, sizeof(buffer), file)) > 0) {
  const tape_status status = tape_index_reader_push(reader, (tape_bytes_view){buffer, size});
  if (status != TAPE_OK) {
    return status;
  }
}
return tape_index_reader_finish(reader);
```

All errors are terminal. Close the reader after an error or when you no
longer need the index.

### Statistics

Get the time ranges on both timelines and the number of messages from a
finished index reader. An empty topic list selects all topics. The ranges are
zero if there are no messages.

```c
typedef struct {
  tape_time_range publish;
  tape_time_range source;
  uint64_t message_count;
} tape_stats;

[[nodiscard]] tape_status tape_index_reader_stats(
    const tape_index_reader* const reader,
    const tape_topic_id* const topics,
    const size_t count,
    tape_stats* const out);
```

### Chunk cache

A `tape_chunk_cache` keeps uncompressed chunks in memory, so that queries over
the same time do not need them again.

```c
typedef struct tape_chunk_cache tape_chunk_cache;

[[nodiscard]] tape_status tape_chunk_cache_open(
    const size_t max_bytes,
    tape_chunk_cache** const out);

void tape_chunk_cache_close(tape_chunk_cache* const cache);
```

Chunks in use by open queries stay in memory even above `max_bytes`. Set it to
zero to keep only them. Use one cache for all queries of a recording, but do
not share it between recordings. Use the cache and its queries from one thread
at a time.

### Queries

Select messages by topic and time. An empty topic list selects all topics.
Both time bounds are inclusive.

```c
typedef struct {
  const tape_topic_id* topics;
  size_t topic_count;
  tape_timeline timeline;
  tape_time_range time;
  bool include_previous;
  size_t max_chunk_bytes;
} tape_query_options;

typedef struct {
  uint64_t offset;
  size_t size;
} tape_byte_range;

typedef struct tape_query tape_query;

[[nodiscard]] tape_status tape_query_open(
    const tape_meta_reader* const meta,
    const tape_index_reader* const index,
    tape_chunk_cache* const cache,
    const tape_query_options* const options,
    tape_query** const out);

[[nodiscard]] tape_status tape_query_next(
    tape_query* const query,
    tape_message* const message,
    tape_byte_range* const needed);

[[nodiscard]] tape_status tape_query_add_chunk(
    tape_query* const query,
    const tape_bytes_view bytes);

void tape_query_close(tape_query* const query);
```

Finish both readers before opening a query. Close the query before the readers
and the cache. The query copies the options. Both the compressed and
uncompressed body of each chunk must fit within `max_chunk_bytes`.

Set `include_previous` to also get the last message before `time.min` from
each selected topic that has one. Use it to restore the state of all topics at
the start of the range. For example, a map written once at the start of
a recording is returned for any later range.

A query does not read `data` itself. `tape_query_next()` returns:

- **`TAPE_OK`** with the next `message` in time order on the selected timeline.
  Messages of one topic with equal timestamps keep their write order.
- **`TAPE_NEED_CHUNK`** with the `needed` bytes of `data`. Read them, pass them
  to `tape_query_add_chunk()` in one piece and call `tape_query_next()` again.
- **`TAPE_EOF`** when there are no more messages.

This example reads chunks from the open file descriptor `data_fd`.

```c
tape_message message;
tape_byte_range needed;
tape_status status;
while ((status = tape_query_next(query, &message, &needed)) != TAPE_EOF) {
  if (status == TAPE_OK) {
    printf("topic %u, %zu bytes\n", message.topic_id, message.payload.size);
    continue;
  }
  if (status != TAPE_NEED_CHUNK) {
    return status;
  }
  uint8_t* const bytes = malloc(needed.size);
  if (!bytes) {
    return TAPE_NO_MEMORY;
  }
  const ssize_t size = pread(data_fd, bytes, needed.size, (off_t)needed.offset);
  status = size < 0 ? TAPE_IO_ERROR
                    : tape_query_add_chunk(query, (tape_bytes_view){bytes, (size_t)size});
  free(bytes);
  if (status != TAPE_OK) {
    return status;
  }
}
```

The query copies what it needs from the chunk, so you can free the buffer.
A truncated chunk returns `TAPE_CORRUPTED`. The payload of a message remains
valid until the next call to `tape_query_next()` or `tape_query_close()`.
