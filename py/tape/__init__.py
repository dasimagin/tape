"""Read and write Tape recording directories."""

from collections.abc import Buffer, Iterable, Iterator
from dataclasses import dataclass
from enum import IntEnum
import logging
import mmap
import os
from pathlib import Path
from uuid import UUID

from . import _native

__all__ = ["Compression", "Message", "Reader", "TimeRange", "Timeline", "TopicDescriptor",
           "TopicStat", "TopicStats", "TypeDescriptor", "Writer"]

_log = logging.getLogger("tape")


class Compression(IntEnum):
    NONE = 0
    LZ4 = 1
    ZSTD = 2


class Timeline(IntEnum):
    PUBLISH = 0
    SOURCE = 1


@dataclass(frozen=True, slots=True)
class TypeDescriptor:
    id: int
    name: str
    encoding: str
    schema: bytes | None


@dataclass(frozen=True, slots=True)
class TopicDescriptor:
    id: int
    name: str
    type_id: int
    compression: Compression


@dataclass(frozen=True, slots=True)
class Message:
    topic_id: int
    publish_ts: int
    source_ts: int
    payload: bytes


@dataclass(frozen=True, slots=True)
class TimeRange:
    """Both bounds are inclusive."""
    min: int
    max: int


@dataclass(frozen=True, slots=True)
class TopicStat:
    """Ranges are zero if there are no messages."""
    publish: TimeRange
    source: TimeRange
    message_count: int


class TopicStats:
    def __init__(self, total: TopicStat, topics: dict[int, TopicStat]):
        self._total = total
        self._topics = topics

    @property
    def total(self) -> TopicStat:
        """All topics together."""
        return self._total

    def topic(self, topic_id: int) -> TopicStat | None:
        """Return None if there is no such topic."""
        return self._topics.get(topic_id)


class _Handle:
    _handle = None

    def __enter__(self):
        self._check_open()
        return self

    def __exit__(self, *exc):
        self.close()

    def _check_open(self):
        if self._handle is None:
            raise ValueError("Recording is closed")


_FILES = ("meta", "index", "data")
_MAX_TS = (1 << 64) - 1


class Writer(_Handle):
    """Create a new recording. Size limits use uncompressed bytes."""

    def __init__(self, path: str | os.PathLike, *, uuid: UUID | None = None,
                 chunk_bytes: int = 1 << 20, chunk_messages: int | None = None,
                 chunk_duration_ns: int | None = None):
        if uuid is not None and uuid.version != 7:
            raise ValueError("Expected a UUIDv7")
        for limit in (chunk_bytes, chunk_messages, chunk_duration_ns):
            if limit is not None and limit <= 0:
                raise ValueError("Chunk limits must be positive")
        root = Path(path)
        root.mkdir()
        paths = [os.fsencode(root / name) for name in _FILES]
        self._handle = _native.Writer(*paths, None if uuid is None else uuid.bytes,
                                      chunk_bytes, chunk_messages or 0, chunk_duration_ns or 0)

    def add_type(self, name: str, encoding: str = "raw", schema: bytes | None = None) -> int:
        """Register a message type and return its ID."""
        self._check_open()
        return self._handle.add_type(name, encoding, schema or b"")

    def add_topic(self, name: str, type_id: int,
                  compression: Compression = Compression.NONE) -> int:
        """Register a topic and return its ID."""
        self._check_open()
        return self._handle.add_topic(name, type_id, int(compression))

    def write(self, topic_id: int, payload: Buffer, publish_ts: int,
              source_ts: int | None = None) -> None:
        """Write a message. Within a topic, neither timestamp may decrease."""
        self._check_open()
        self._handle.write(topic_id, payload, publish_ts,
                           publish_ts if source_ts is None else source_ts)

    def close(self) -> None:
        if self._handle is not None:
            handle, self._handle = self._handle, None
            handle.close()

    def __del__(self):
        try:
            self.close()
        except Exception:
            _log.exception("Failed to close the writer")


def _map(path):
    with path.open("rb") as f:
        return mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)


class Reader(_Handle):
    """Read a complete recording. Keep the files unchanged while reading."""

    def __init__(self, path: str | os.PathLike, *, max_chunk_bytes: int = 256 << 20,
                 max_cache_bytes: int = 256 << 20):
        root = Path(path)
        self._handle = _native.Reader(*(_map(root / name) for name in _FILES),
                                      max_chunk_bytes, max_cache_bytes)
        self._uuid = UUID(bytes=self._handle.uuid())
        self._types = [TypeDescriptor(type_id, name, encoding, schema or None)
                       for type_id, name, encoding, schema in self._handle.types()]
        self._topics = [TopicDescriptor(topic_id, name, type_id, Compression(compression))
                        for topic_id, name, type_id, compression in self._handle.topics()]
        self._stats = TopicStats(self._stat([]), {t.id: self._stat([t.id]) for t in self._topics})

    def _stat(self, topic_ids):
        publish_min, publish_max, source_min, source_max, count = self._handle.stats(topic_ids)
        return TopicStat(TimeRange(publish_min, publish_max), TimeRange(source_min, source_max),
                         count)

    @property
    def uuid(self) -> UUID:
        return self._uuid

    @property
    def types(self) -> list[TypeDescriptor]:
        return list(self._types)

    @property
    def topics(self) -> list[TopicDescriptor]:
        return list(self._topics)

    @property
    def stats(self) -> TopicStats:
        return self._stats

    def query(self, *, topics: Iterable[str] = (), timeline: Timeline = Timeline.PUBLISH,
              time: TimeRange | None = None,
              include_previous: bool = False) -> Iterator[Message]:
        """Iterate matching messages in time order. No topics select all of them.

        Set include_previous to add the last message before time.min from each topic.
        """
        self._check_open()
        ids = {t.name: t.id for t in self._topics}
        topic_ids = []
        for name in topics:
            if name not in ids:
                raise ValueError(f"Unknown topic: {name}")
            topic_ids.append(ids[name])
        if time is None:
            time = TimeRange(0, _MAX_TS)
        return self._iterate(self._handle.query(topic_ids, int(timeline), time.min, time.max,
                                                include_previous))

    def _iterate(self, query):
        while True:
            self._check_open()
            try:
                message = next(query)
            except StopIteration:
                return
            yield Message(*message)

    def close(self) -> None:
        self._handle = None
