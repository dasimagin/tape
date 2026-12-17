---
title: Meta
weight: 2
description: Binary layout of the tape uuid, type and topic descriptors, and optional index segments.
---

## Binary layout

`Meta` stores records after the [file header](../#file-header).
Records of different kinds may be interleaved.

```text
meta   = uuid[16] record*
record = kind:u8 payload_size:u32 payload[payload_size]
bytes  = size:u32 data[size]
```

All integers are unsigned and little-endian. Sizes and offsets are in
bytes. Fields have no padding. Names use `utf8` without a trailing `null` byte.

| Kind | Payload |
| --- | --- |
| `1` | [Type descriptor](#type-descriptor) |
| `2` | [Topic descriptor](#topic-descriptor) |
| `3` | [Index segment](#index-segment) |

## Type descriptor

| Field | Type | Meaning |
| --- | --- | --- |
| `type_id` | `u32` | Unique among types |
| `encoding` | `u16` | Message encoding |
| `name` | `bytes` | Nonempty type name |
| `schema` | `bytes` | Zero length if absent |

| Value | Encoding | Example name |
| --- | --- | --- |
| 0 | `RAW` (opaque bytes) | `image/jpeg` |
| 1 | `FBS` (FlatBuffers) | `robot.Imu` |
| 2 | `PBF` (Protocol Buffers) | `robot.Pose` |

## Topic descriptor

| Field | Type | Meaning |
| --- | --- | --- |
| `topic_id` | `u32` | Unique among topics |
| `type_id` | `u32` | One fixed type per topic |
| `compression` | `u16` | Fixed for all chunks of this topic |
| `name` | `bytes` | Nonempty, unique within the tape |

Example topic record for `/imu` with `zstd`, including the record header.

```text
02  12 00 00 00  07 00 00 00  05 00 00 00  02 00  04 00 00 00  2f 69 6d 75
    payload: 18  topic: 7     type: 5      zstd   length: 4    /imu
```

### Compression

The topic descriptor sets the codec for all chunks of that topic.
Each [chunk body](../data/#chunk-header) can be decoded independently.

| Value | Compression | Stored body |
| --- | --- | --- |
| 0 | `none` | Uncompressed messages, `stored_size = raw_size` |
| 1 | `lz4` | One lz4 block |
| 2 | `zstd` | One zstd frame |

## Index segment

Each optional index segment covers consecutive `index` entries for one topic.
Segments are ordered by offset and do not overlap.

| Field | Type | Meaning |
| --- | --- | --- |
| `topic_id` | `u32` | Topic shared by all entries |
| `offset` | `u64` | Entry offset in `index` |
| `length` | `u64` | Positive multiple of 60 bytes |
| `publish_min` | `u64` | Earliest publication time |
| `publish_max` | `u64` | Latest publication time |
| `source_min` | `u64` | Earliest source time |
| `source_max` | `u64` | Latest source time |

- **Time ranges** are inclusive.
- **Writes** append each segment record after the corresponding index entries.
- **Reads** include all gaps and the uncovered tail. Without segments,
  readers scan all entries after the header.
