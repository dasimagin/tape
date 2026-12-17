---
title: Index
weight: 3
url: /format/index/
description: Binary layout, chunk commits and the stop token.
---

## Binary layout

`Index` uses one 60-byte entry per chunk, in
`data` write order. Entries follow the [file header](../#file-header)
without padding. All integers are unsigned and little-endian.

```text
index = uuid[16] entry[60]* stop[60]?
```

Appending a complete, valid entry to `index` commits the corresponding chunk.

## Chunk descriptor

| Field | Type | Meaning |
| --- | --- | --- |
| `topic_id` | `u32` | [Topic](../meta/#topic-descriptor) in `meta` |
| `offset` | `u64` | Absolute byte offset in `data`, at least 16 |
| `length` | `u64` | Stored bytes including the chunk header |
| `publish_min` | `u64` | Earliest publication time |
| `publish_max` | `u64` | Latest publication time |
| `source_min` | `u64` | Earliest source time |
| `source_max` | `u64` | Latest source time |
| `message_count` | `u64` | Number of messages in the chunk |

- **Byte ranges** are nonempty, ordered by offset and disjoint.
- **Time ranges** are inclusive and may overlap across chunks.

## Committing a chunk

1. Append new type and topic descriptors to `meta`.
2. Append the complete chunk to `data`.
3. Append the entry to `index`.

For durable commits, persist the descriptors and chunk before the entry.
Writers may batch writes while preserving this order. A streaming reader
can deliver each committed chunk without waiting for an index segment.

## Stop token

The writer appends 60 zero bytes to `index` to signal the end of the
recording. No entries may follow the stop token.
