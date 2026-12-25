---
title: Index
weight: 3
url: /format/index/
description: Binary layout and chunk descriptors.
---

## Binary layout

`Index` uses one 60-byte entry per chunk, in
`data` write order. Entries follow the [file header](../#file-header)
without padding.

```text
index = file_header[32] entry[60]*
```

An empty index contains only the 32-byte header. The remaining file size
must be a multiple of 60 bytes.

## Chunk descriptor

| Field | Type | Meaning |
| --- | --- | --- |
| `topic_id` | `u32` | [Topic](../meta/#topic-descriptor) in `meta` |
| `offset` | `u64` | Absolute byte offset in `data`, at least 32 |
| `length` | `u64` | Stored bytes including the chunk header |
| `publish_min` | `u64` | Earliest publication time |
| `publish_max` | `u64` | Latest publication time |
| `source_min` | `u64` | Earliest source time |
| `source_max` | `u64` | Latest source time |
| `message_count` | `u64` | Number of messages in the chunk |

- **Byte ranges** are nonempty, ordered by offset and disjoint.
- **Time ranges** are inclusive. Within a topic, they are ordered on both
  timelines and may share only a bound. Different topics may overlap.

## Committing a chunk

1. Append new type and topic descriptors to `meta`.
2. Append the complete chunk to `data`.
3. Append the entry to `index`.

For durable commits, persist the descriptors and chunk before the entry.
Writers may batch writes while preserving this order.
