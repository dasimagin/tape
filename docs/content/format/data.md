---
title: Data
weight: 4
description: Per-topic chunks, timestamped messages and compression.
---

## Binary layout

`data` stores chunks in write order after the
[file header](../#file-header). Each chunk holds messages from one topic.
All integers are unsigned and little-endian. Fields have no padding.

```text
data    = uuid[16] | chunk*
chunk   = header[32] | body[stored_size]
decoded = message[message_count]
```

## Chunk header

| Offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `topic_id` | `u32` | [Topic](../meta/#topic-descriptor) in `meta` |
| 4 | `reserved` | `u32` | Zero |
| 8 | `message_count` | `u64` | Number of messages, at least one |
| 16 | `stored_size` | `u64` | Body size on disk in bytes |
| 24 | `raw_size` | `u64` | Body size after decompression in bytes |

The [index entry](../index/#chunk-descriptor) points to the first byte
of the chunk header. Its `length` is `32 + stored_size`. Only chunks
referenced by complete, valid index entries are committed.

## Message

Offsets are relative to the start of each message in the decoded body.

| Offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `publish_ts` | `u64` | Publication time |
| 8 | `source_ts` | `u64` | Source time |
| 16 | `size` | `u64` | Payload size in bytes |
| 24 | `payload` | `byte[size]` | Serialized message |

Messages are contiguous. Each occupies `24 + size` bytes, including
messages with an empty payload. Their sizes sum to `raw_size`.

Example uncompressed body with one message (27 bytes, hexadecimal).

```text
69 00 00 00 00 00 00 00   publish_ts = 105
5a 00 00 00 00 00 00 00   source_ts  = 90
03 00 00 00 00 00 00 00   size       = 3
01 00 02                  payload
```

## Compression

The [topic descriptor](../meta/#topic-descriptor) in `meta` specifies
`compression` once per topic. Each chunk body can be decoded independently.

| Compression | Stored body |
| --- | --- |
| `none` | Uncompressed messages, `stored_size = raw_size` |
| `lz4` | One independent lz4 block |
| `zstd` | One independent zstd frame |
