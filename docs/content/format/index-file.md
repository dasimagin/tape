---
title: Index
weight: 3
url: /format/index/
description: Binary layout, time lookup and chunk commits.
---

## Binary layout

`index` uses one 64-byte entry per chunk, in
`data` write order. Entries follow the [file header](../#file-header)
without padding. All integers are unsigned and little-endian.

```text
index        = uuid[16] | entry[64]* | stop[64]?
entry_offset = 16 + 64 * i    (i starts at 0)
```

## Chunk descriptor

| Entry offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `topic_id` | `u32` | [Topic](../meta/#topic-descriptor) in `meta` |
| 4 | `offset` | `u64` | Absolute byte offset in `data`, at least 16 |
| 12 | `length` | `u64` | Stored bytes including the chunk header |
| 20 | `publish_min` | `u64` | Earliest publication time |
| 28 | `publish_max` | `u64` | Latest publication time |
| 36 | `source_min` | `u64` | Earliest source time |
| 44 | `source_max` | `u64` | Latest source time |
| 52 | `message_count` | `u64` | Number of messages in the chunk |
| 60 | `crc32c` | `u32` | CRC-32C of entry bytes 0 through 59 |

- **Byte ranges** are nonempty, ordered by offset and disjoint.
  The exclusive end `offset + length` must fit in `u64`.
- **Time ranges** are inclusive and may overlap across chunks.
  Use `[0, 2^64 - 1]` for unknown bounds.
- **Index segments** in [`meta`](../meta/#index-segment) cover whole
  entries. Each segment starts at an entry boundary.

## Chunk mapping

Example file offsets in bytes for the [Overview](../) recording.

```text
index   0          16           80           144          208
        [ uuid   ] [ entry A  ] [ entry C  ] [ entry B  ]
                        |            |            |
                        v            v            v
        [ uuid   ] [ /imu A   ] [ /camera  ] [ /imu B   ]
data    0          16           528          8720         9232
```

| Chunk | Offset in `index` | `topic_id` | Offset in `data` | `length` |
| --- | ---: | ---: | ---: | ---: |
| A | 16 | 7 | 16 | 512 |
| C | 80 | 8 | 528 | 8192 |
| B | 144 | 7 | 8720 | 512 |

## Timelines

- `publish_ts` (primary) tracks when each message was published.
- `source_ts` tracks when the source generated the data.

| `/imu` chunk | `publish_ts` (ms) | `source_ts` (ms) |
| --- | --- | --- |
| A | 100-119 | 80-110 |
| B | 120-139 | 95-125 |

At 100 ms, `publish_ts` selects A. `source_ts` selects both A and B.

## Committing a chunk

1. Append new type and topic descriptors to `meta`.
2. Append the complete chunk to `data`.
3. Append the entry to `index`. A complete, valid entry commits the chunk.

For durable commits, persist the descriptors and chunk before the entry.
Writers may batch writes while preserving this order. A streaming reader
can deliver each committed chunk without waiting for an index segment.

## Stop token

On close, the writer flushes pending chunks and index segments, then
appends one final 64-byte record to `index`. No entry may follow it.

| Offset | Size | Value |
| --- | --- | --- |
| 0 | 60 | All zero bytes |
| 60 | 4 | Little-endian CRC-32C of the 60 zero bytes |

A chunk always has a positive length. The stop token has no corresponding
chunk or segment. A live reader can stop immediately on receiving it.
EOF without a valid token leaves completion unknown. Previously committed
chunks remain readable.
