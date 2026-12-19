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
| `encoding` | `bytes` | Nonempty message encoding identifier |
| `name` | `bytes` | Nonempty type name |
| `schema` | `bytes` | Zero length if absent |

The writer defaults to `raw` for an omitted or empty encoding.
Consumers can define custom identifiers such as `custom.imu`.
Tape stores the identifier as `utf8` without `null` bytes.

| Encoding | Format | Example name |
| --- | --- | --- |
| `raw` | Opaque bytes | `image/jpeg` |
| `fbs` | FlatBuffers | `robot.Imu` |
| `pbf` | Protocol Buffers | `robot.Pose` |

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
- **Coverage** is per topic. Segments cover a contiguous prefix of the topic's
  index entries or are absent entirely.
- **Writes** append each segment after its entries. A topic change ends
  the current segment, even if it has not reached the size limit.
- **Reads** check matching segments and scan the tail after the topic's last
  segment, regardless of the requested time range. Without segments for
  that topic, start at the first entry.
