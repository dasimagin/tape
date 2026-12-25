---
title: Meta
weight: 2
description: Binary layout of the type and topic descriptors.
---

## Binary layout

`Meta` stores records after the [file header](../#file-header).
Records of different kinds may be interleaved.

```text
meta   = file_header[32] record*
record = kind:u8 payload_size:u32 payload[payload_size]
```

Sizes and offsets are in bytes. Fields have no padding.
Names use `utf8` without a trailing `null` byte.

| Kind | Payload |
| --- | --- |
| `1` | [Type descriptor](#type-descriptor) |
| `2` | [Topic descriptor](#topic-descriptor) |

Readers skip records of unknown kinds.
Readers reject files with type or topic IDs out of order.

## Type descriptor

| Field | Type | Meaning |
| --- | --- | --- |
| `type_id` | `u32` | Position among types, starting at 0 |
| `encoding_size` | `u32` | Size of `encoding` |
| `name_size` | `u32` | Size of `name` |
| `schema_size` | `u32` | Size of `schema`, zero if absent |
| `encoding` | `byte[encoding_size]` | Nonempty message encoding identifier |
| `name` | `byte[name_size]` | Nonempty, unique within the tape |
| `schema` | `byte[schema_size]` | Message schema |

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
| `topic_id` | `u32` | Position among topics, starting at 0 |
| `type_id` | `u32` | Type stored earlier in the file |
| `compression` | `u16` | Fixed for all chunks of this topic |
| `name_size` | `u32` | Size of `name` |
| `name` | `byte[name_size]` | Nonempty, unique within the tape |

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
| 0 | `none` | Uncompressed messages, `compressed_size = uncompressed_size` |
| 1 | `lz4` | One lz4 block |
| 2 | `zstd` | One zstd frame |
