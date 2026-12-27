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

`tape.Writer(path)` creates a directory containing `meta`, `index` and
`data`. If the directory exists, it raises `FileExistsError`.

Use the writer in a `with` statement or call `close()` to finish the
recording. Otherwise, the writer closes when it is destroyed and logs any
error to the `tape` logger.

```python
class Writer:
    def __init__(
        self,
        path: str | os.PathLike,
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

## Reader

`tape.Reader(path)` opens a directory containing `meta`, `index` and `data`.
Open a complete recording and keep its files unchanged while reading.
Use the reader in a `with` statement or call `close()` to release them.

```python
class Reader:
    def __init__(
        self,
        path: str | os.PathLike,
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
        topics: Iterable[str] = (),
        timeline: Timeline = Timeline.PUBLISH,
        time: TimeRange | None = None,
        include_previous: bool = False,
    ) -> Iterator[Message]: ...

    def close(self) -> None: ...
```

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

Select messages by topic name and time. An empty topic list selects all
topics. Omit `time` to select the whole recording. Both time bounds are
inclusive.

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

Set `include_previous` to also get the last message before `time.min` from
each selected topic that has one. Use it to restore the state of all topics at
the start of the range. For example, a map written once at the start of
a recording is returned for any later range.

Payloads are copies and remain valid after the reader closes. Reading the
next message of a query after `close()` raises `ValueError`.

### Example

{{< example "py/examples/reader.py" "python" >}}
