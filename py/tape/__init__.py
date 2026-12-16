"""Read and write Tape recording directories."""

import asyncio
from collections.abc import AsyncIterator, Iterable, Iterator
from dataclasses import dataclass
from enum import IntEnum
import math
import mmap
import os
from pathlib import Path
from uuid import uuid4

from . import _native

__all__ = ["Compression", "Encoding", "Message", "Reader", "Timeline", "Topic", "Writer"]


class Encoding(IntEnum):
    RAW = 0
    FBS = 1
    PBF = 2


class Compression(IntEnum):
    NONE = 0
    LZ4 = 1
    ZSTD = 2


class Timeline(IntEnum):
    PUBLISH = 0
    SOURCE = 1


@dataclass(frozen=True, slots=True)
class Topic:
    id: int
    name: str
    message_type: str
    encoding: Encoding
    compression: Compression
    schema: bytes


@dataclass(frozen=True, slots=True)
class Message:
    topic: Topic
    publish_ts: int
    source_ts: int
    payload: bytes


class _Topics:
    def __init__(self):
        self._names = {}
        self._ids = {}

    def __getitem__(self, name: str) -> Topic:
        return self._names[name]

    def __len__(self):
        return len(self._names)

    def __iter__(self) -> Iterator[Topic]:
        return iter(self._names.values())

    def _insert(self, topic):
        self._names[topic.name] = self._ids[topic.id] = topic
        return topic

    def _resolve(self, topic):
        if isinstance(topic, str):
            return self[topic].id
        if not isinstance(topic, Topic) or self._ids.get(topic.id) is not topic:
            raise ValueError("Topic belongs to a different recording handle")
        return topic.id


class _WriterTopics(_Topics):
    def __init__(self, writer):
        super().__init__()
        self._writer = writer

    def add(self, name: str, message_type: str, *, encoding=Encoding.RAW,
            compression=Compression.NONE, schema: bytes = b"") -> Topic:
        if name in self._names:
            raise ValueError(f"Duplicate topic: {name}")
        if not name or not message_type or "\0" in name or "\0" in message_type:
            raise ValueError("Expected nonempty names without NUL bytes")
        encoding = Encoding(encoding)
        compression = Compression(compression)
        schema = bytes(schema)
        topic_id = self._writer.add(name, message_type, int(encoding), int(compression), schema)
        return self._insert(Topic(topic_id, name, message_type, encoding, compression, schema))


class _Handle:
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

    def __init__(self, path: str | os.PathLike, *, chunk_bytes: int = 1 << 20,
                 chunk_messages: int = 0, segment_entries: int = 256):
        if chunk_bytes <= 0 or chunk_messages < 0 or segment_entries < 0:
            raise ValueError("Invalid chunk or segment limits")
        root = Path(path)
        root.mkdir()
        paths = [os.fsencode(root / name) for name in _FILES]
        self._handle = _native.Writer(*paths, uuid4().bytes, chunk_bytes, chunk_messages,
                                      segment_entries)
        self.topics = _WriterTopics(self._handle)

    def write(self, topic: Topic | str, payload, publish_ts: int, source_ts: int | None = None):
        self._check_open()
        self._handle.write(self.topics._resolve(topic), payload, publish_ts,
                           publish_ts if source_ts is None else source_ts)

    def flush(self):
        self._check_open()
        self._handle.flush()

    def close(self):
        if self._handle is not None:
            handle, self._handle = self._handle, None
            handle.close()


def _map(path):
    with path.open("rb") as f:
        return mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)


def _batch(cursor):
    # Bound prefetch by both message count and payload size.
    items = []
    size = 0
    while len(items) < 256 and size < 1 << 20:
        item = next(cursor, None)
        if item is None:
            break
        items.append(item)
        size += len(item[3])
    return items


class Reader(_Handle):
    """Read the committed snapshot visible when the recording was opened."""

    def __init__(self, path: str | os.PathLike, *, max_body_size: int = 256 << 20):
        self._root = Path(path).absolute()
        self._limit = max_body_size
        self._handle, self._index_size = self._snapshot()
        self.topics = _Topics()
        for topic in self._topics(self._handle):
            self.topics._insert(topic)

    def _snapshot(self):
        root = self._root
        # Map the index first so newly appended entries cannot reference
        # metadata or data beyond the mappings acquired afterwards.
        index = _map(root / "index")
        handle = _native.Reader(_map(root / "meta"), index, _map(root / "data"), self._limit)
        return handle, len(index)

    @staticmethod
    def _topics(handle):
        for key, name, typ, enc, codec, schema in handle.topics():
            yield Topic(key, name, typ, Encoding(enc), Compression(codec), schema)

    @property
    def finished(self) -> bool:
        """Whether the snapshot ends with a valid stop token."""
        self._check_open()
        return self._handle.finished

    def read(self, topics: Iterable[str | Topic] | str | Topic | None = None, *,
             start: int = 0, end: int = _MAX_TS, timeline=Timeline.PUBLISH) -> Iterator[Message]:
        """Iterate matching messages in recording order, including both endpoints."""
        cursor = self._query(topics, start, end, timeline)
        return self._iterate(cursor)

    def _query(self, topics, start, end, timeline):
        self._check_open()
        if start > end:
            raise ValueError("start must not exceed end")
        if isinstance(topics, (str, Topic)):
            topics = [topics]
        ids = [] if topics is None else [self.topics._resolve(t) for t in topics]
        return self._handle.read(ids, topics is None, start, end, int(Timeline(timeline)))

    def _refresh(self, size, cursor):
        if (self._root / "index").stat().st_size == size:
            return None
        handle, size = self._snapshot()
        return handle, size, handle.resume(cursor), list(self._topics(handle))

    async def stream(self, topics: Iterable[str | Topic] | str | Topic | None = None, *,
                     start: int = 0, end: int = _MAX_TS, timeline=Timeline.PUBLISH,
                     poll_interval: float = 0.05) -> AsyncIterator[Message]:
        """Yield existing and new commits in recording order until the writer closes."""
        if not math.isfinite(poll_interval) or poll_interval <= 0:
            raise ValueError("poll_interval must be finite and positive")
        cursor = self._query(topics, start, end, timeline)
        handle, size = self._handle, self._index_size
        by_id = self.topics._ids.copy()
        while True:
            while batch := await asyncio.to_thread(_batch, cursor):
                for key, publish, source, payload in batch:
                    self._check_open()
                    yield Message(by_id[key], publish, source, payload)
            if handle.finished:
                return
            while True:
                self._check_open()
                update = await asyncio.to_thread(self._refresh, size, cursor)
                if update is not None:
                    handle, size, cursor, descriptors = update
                    for topic in descriptors:
                        by_id.setdefault(topic.id, topic)
                    break
                await asyncio.sleep(poll_interval)

    def _iterate(self, cursor):
        while True:
            self._check_open()
            try:
                key, publish, source, payload = next(cursor)
            except StopIteration:
                return
            yield Message(self.topics._ids[key], publish, source, payload)

    def close(self):
        self._handle = None
