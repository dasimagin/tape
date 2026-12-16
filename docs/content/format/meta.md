---
title: Meta
weight: 2
description: Binary layout of the tape uuid, type and topic descriptors, and optional index segments.
---

## Binary layout

The [file header](../#file-header) contains the tape `uuid`. Records
start at offset 16 and may be interleaved.

```text
meta   = uuid[16] | record*
record = kind:u8 | payload_size:u32 | payload[payload_size]
bytes  = size:u32 | data[size]
```

All integers are unsigned and little-endian. Sizes and offsets are in
bytes. Fields have no padding. Names use `utf8` without a trailing `null` byte.

| Kind | Payload | Size excluding the 5-byte header |
| --- | --- | --- |
| `1` | [Type descriptor](#type-descriptor) | `14 + name_size + schema_size` |
| `2` | [Topic descriptor](#topic-descriptor) | `12 + name_size` |
| `3` | [Index segment](#index-segment) | `52` |

## Type descriptor

| Payload offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `type_id` | `u32` | Unique among types |
| 4 | `encoding` | `u16` | Message encoding |
| 6 | `name` | `bytes` | Nonempty type name |
| `10 + name_size` | `schema` | `bytes` | Zero length if absent |

| Value | Encoding | Example name |
| --- | --- | --- |
| 0 | `RAW` (opaque bytes) | `image/jpeg` |
| 1 | `FBS` (FlatBuffers) | `robot.Imu` |
| 2 | `PBF` (Protocol Buffers) | `robot.Pose` |

## Topic descriptor

| Payload offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `topic_id` | `u32` | Unique among topics |
| 4 | `type_id` | `u32` | One fixed type per topic |
| 8 | `name` | `bytes` | Nonempty, unique within the tape |

Example record for `/imu` in hexadecimal, including the header.

```text
02  10 00 00 00  07 00 00 00  05 00 00 00  04 00 00 00  2f 69 6d 75
    payload: 16  topic: 7     type: 5      length: 4    /imu
```

## Index segment

An optional index segment record describes a contiguous run of complete
`index` entries for one topic.

| Payload offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `topic_id` | `u32` | Topic shared by all entries |
| 4 | `offset` | `u64` | Absolute offset in `index`, at least 16 |
| 12 | `length` | `u64` | Segment size, greater than zero |
| 20 | `publish_min` | `u64` | Earliest publication time |
| 28 | `publish_max` | `u64` | Latest publication time |
| 36 | `source_min` | `u64` | Earliest source time |
| 44 | `source_max` | `u64` | Latest source time |

- **Byte ranges** are ordered by offset and must not overlap.
  The exclusive end `offset + length` must fit in `u64`.
- **Time ranges** are inclusive. Use `[0, 2^64 - 1]` for unknown bounds.
- **Writes** append each segment record after the corresponding index entries.
- **Reads** include all gaps and the uncovered tail. Without segments,
  readers scan all entries after the header.
