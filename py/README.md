# Tape for Python

The C core handles topic registration, chunk boundaries, index commits and
interval queries. Python uses nanobind and maps the three files in a recording
directory for reading. The public API uses messages and topics.

```python
import tape

with tape.Writer("recording", chunk_bytes=1 << 20, chunk_messages=0,
                 segment_entries=256) as writer:
    imu = writer.topics.add("/imu", "robot.Imu", encoding=tape.Encoding.FBS,
                            compression=tape.Compression.ZSTD, schema=schema_bytes)
    writer.write(imu, sample, publish_ts=100, source_ts=80)

with tape.Reader("recording") as reader:
    for topic in reader.topics:
        print(topic.name, topic.message_type)
    for message in reader.read(topics=["/imu"], start=80, end=90,
                               timeline=tape.Timeline.SOURCE):
        print(message.topic.name, message.publish_ts, message.payload)
```

- A writer creates a new directory with meta, index and data files sharing
  one UUIDv4. Existing recordings are never overwritten.
- A topic has a unique name and a fixed type, encoding, optional schema and
  compression setting. Encoding defaults to RAW and compression to NONE.
- Consecutive messages for one topic form a chunk. A topic change, the
  raw byte limit (including 24 bytes per message), the message count
  limit, flush or close ends a chunk. A larger message occupies its own
  chunk. Set chunk_messages to zero to disable the count limit.
- Each committed chunk adds one index entry. A segment covers consecutive
  entries of the same topic. It is written after segment_entries entries,
  or on flush or close. Short runs interrupted by a topic change remain
  uncovered. Set segment_entries to zero to disable segments.
- The writer appends the index entry after the corresponding chunk.
  Flush makes writes visible but does not guarantee power-loss durability.
- Timestamps are unsigned 64-bit integers. A missing source timestamp
  defaults to the publication timestamp. Duplicates and decreasing times
  are allowed. Reads preserve write order and include both endpoints.
- Reads select all topics and publication time by default. Pass topic
  names or Topic objects from the same reader. An empty selection yields
  no messages. Returned payloads remain valid after the reader closes.
- Readers use a snapshot of the three files and only follow committed
  index entries. The default limit for each stored or decoded chunk body
  is 256 MiB. Override max_body_size for larger recordings.
- Reader.read() is a finite lazy iterator. Reader.finished indicates whether
  the snapshot ends in a valid stop token. Only Writer.close() writes it.
  Reopen the reader to see newly committed chunks.

## Async streaming

```python
with tape.Reader("recording") as reader:
    async for message in reader.stream("/imu"):
        print(message.publish_ts, message.payload)
```

Reader.stream() accepts the same filters as read(). Each stream starts at
the beginning, then follows new commits in index order until a valid stop
token. Time bounds filter messages even when timestamps decrease. Explicit
topics must exist in the initial snapshot. With no topic filter, new topics
are included. The original read() snapshot, topics and finished stay fixed.

At the live edge, poll_interval controls the delay between checks in seconds
(default 0.05). The cursor resumes at the first uncommitted index entry.
A partial entry or a writer crash leaves the stream waiting. Use task
cancellation or asyncio.timeout() to bound the wait.
