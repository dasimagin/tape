---
title: Python
weight: 3
---

Write one message to `/imu` and read it back from a new recording.

```sh
bazel build //py/examples:writer //py/examples:reader
recording="$(mktemp -d)/recording"
bazel run //py/examples:writer -- "$recording"
bazel run //py/examples:reader -- "$recording"
```

## Common

Before writing a message, register its type once per tape. Multiple
topics can share the same type.

```python
@dataclass(frozen=True, slots=True)
class TypeDescriptor:
    id: int
    name: str
    encoding: str
    schema: bytes | None
```

Next, associate the type with a unique topic name and choose how to
compress its chunks. For example, `/imu/front` and `/imu/rear` can share
a type but use different compression settings.

```python
class Compression(IntEnum):
    NONE = 0
    LZ4 = 1
    ZSTD = 2

@dataclass(frozen=True, slots=True)
class TopicDescriptor:
    id: int
    name: str
    type_id: int
    compression: Compression
```

Reusing a topic or type name raises `ValueError`.

## Writer

Choose where to store the tape when you open the writer. Use it in a `with`
statement or call `close()` to finish the recording. Otherwise, the writer
closes when it is destroyed and logs any error to the `tape` logger.

- **Local files:** `tape.Writer(path)` creates a directory containing
  `meta`, `index` and `data`. If the directory exists, it raises
  `FileExistsError`.
- **Custom storage:** Pass your own [`tape.Sink`](#sink) to `tape.Writer()`.

```python
class Writer:
    def __init__(
        self,
        target: str | os.PathLike | Sink,
        *,
        uuid: UUID | None = None,
        chunk_bytes: int = 1 << 20,
        chunk_messages: int | None = None,
        chunk_duration_ns: int | None = None,
    ): ...

    def add_type(
        self,
        name: str,
        encoding: str = "raw",
        schema: bytes | None = None,
    ) -> int: ...

    def add_topic(
        self,
        name: str,
        type_id: int,
        compression: Compression = Compression.NONE,
    ) -> int: ...

    def write(
        self,
        topic_id: int,
        payload: Buffer,
        publish_ts: int,
        source_ts: int | None = None,
    ) -> None: ...

    def close(self) -> None: ...
```

`add_type()` and `add_topic()` return the ID of the new type or topic.

Within a topic, neither timestamp may decrease. Otherwise, `write()` raises
`ValueError` and skips the message. The writer remains usable.
Different topics are independent.

### Options

The strictest enabled limit wins. The writer ends the chunk as soon as
it reaches any limit, or before the next message would exceed one.

- **`uuid`** identifies the recording and must be a UUIDv7. A new one is
  generated if omitted.
- **`chunk_bytes`** limits the size of uncompressed messages including
  their headers in a chunk.
- **`chunk_messages`** limits the number of messages per chunk.
- **`chunk_duration_ns`** limits the span between the earliest and latest
  `publish_ts` values in a chunk, in nanoseconds.

`chunk_bytes` must be positive. `None` disables any other limit.
A single oversized message stays intact in its own chunk.

### Example

Both timestamps are in nanoseconds. Omit `source_ts` to use `publish_ts`
for both.

{{< example "py/examples/writer.py" "python" >}}

### Sink

A sink groups three independent, append-only outputs. The writer sends
type and topic definitions to `meta`, message chunks to `data` and the
location of each committed chunk to `index`.

```python
class Output(Protocol):
    def write(self, data: bytes, /) -> int: ...

@dataclass(frozen=True, slots=True)
class Sink:
    meta: Output
    index: Output
    data: Output
```

Any binary file object can serve as an output. Each output starts empty.
`write()` returns the number of bytes written. The writer retries short
writes. If `write()` raises an exception, the writer raises it to the caller
and cannot be used again.

The caller owns the outputs and closes them after the writer closes.

```python
sink = tape.Sink(meta=io.BytesIO(), index=io.BytesIO(), data=io.BytesIO())
with tape.Writer(sink) as writer:
    ...
data = sink.data.getvalue()
```

## Reader

Open a complete recording and keep its files unchanged while reading.
Use the reader in a `with` statement or call `close()` to release them.

- **Local files:** `tape.Reader(path)` opens a directory containing `meta`,
  `index` and `data`.
- **Custom storage:** Pass your own `tape.Source` to `tape.Reader()`.

```python
class Reader:
    def __init__(
        self,
        source: str | os.PathLike | Source,
        *,
        max_chunk_bytes: int = 256 << 20,
        max_cache_bytes: int = 256 << 20,
    ): ...

    @property
    def uuid(self) -> UUID: ...

    @property
    def types(self) -> list[TypeDescriptor]: ...

    @property
    def topics(self) -> list[TopicDescriptor]: ...

    @property
    def stats(self) -> TopicStats: ...

    def query(
        self,
        *,
        topics: Iterable[str] | None = None,
        timeline: Timeline = Timeline.PUBLISH,
        time: TimeRange | None = None,
    ) -> Iterator[Message]: ...

    def close(self) -> None: ...
```

The index of a type or topic in its list is its ID.

Use a reader and its queries from one thread at a time.

### Memory limits

- **`max_chunk_bytes`** limits the size of a single chunk, both compressed
  and uncompressed. Reading a larger chunk raises `ValueError`.
- **`max_cache_bytes`** limits the uncompressed chunks kept in memory, so
  that queries over the same time do not read them again. Chunks in use by
  open queries stay in memory even above the limit. Set it to zero to keep
  only them.

### Statistics

Get the time ranges on both timelines and the number of messages without
reading `data`.

```python
@dataclass(frozen=True, slots=True)
class TimeRange:
    min: int
    max: int

@dataclass(frozen=True, slots=True)
class TopicStat:
    publish: TimeRange
    source: TimeRange
    message_count: int

class TopicStats:
    @property
    def total(self) -> TopicStat: ...

    def topic(self, topic_id: int) -> TopicStat | None: ...
```

`total` covers all topics. `topic()` returns `None` if there is no such
topic. The ranges are zero if there are no messages.

### Queries

Select messages by topic name and time. Omit `topics` to select all topics
and `time` to select the whole recording. An empty topic list selects no
messages. Both time bounds are inclusive.

```python
class Timeline(IntEnum):
    PUBLISH = 0
    SOURCE = 1

@dataclass(frozen=True, slots=True)
class Message:
    topic_id: int
    publish_ts: int
    source_ts: int
    payload: bytes
```

`query()` returns the matching messages in time order on the selected
timeline. Messages of one topic with equal timestamps keep their write order.
An unknown topic name raises `ValueError`.

Payloads are copies and remain valid after the reader closes. Reading the
next message of a query after `close()` raises `ValueError`.

### Example

{{< example "py/examples/reader.py" "python" >}}
