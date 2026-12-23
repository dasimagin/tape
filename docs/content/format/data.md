---
title: Data
weight: 4
description: Per-topic chunks, timestamped messages and compression.
---

## Binary layout

`Data` stores chunks in write order after the
[file header](../#file-header). Each chunk holds messages from one topic
and uses its [compression setting](../meta/#compression).
All integers are unsigned and little-endian. Fields have no padding.

```text
data    = file_header[32] chunk*
chunk   = header[28] body[stored_size]
decoded = message[message_count]
```

## Chunk header

| Field | Type | Meaning |
| --- | --- | --- |
| `topic_id` | `u32` | [Topic](../meta/#topic-descriptor) in `meta` |
| `message_count` | `u64` | Number of messages, at least one |
| `stored_size` | `u64` | Body size on disk in bytes |
| `raw_size` | `u64` | Body size after decompression in bytes |

The [index entry](../index/#chunk-descriptor) points to the first byte
of the chunk header. Its `length` is `28 + stored_size`. Only chunks
referenced by complete, valid index entries are committed.

## Message

| Field | Type | Meaning |
| --- | --- | --- |
| `publish_ts` | `u64` | Publication time in nanoseconds |
| `source_ts` | `u64` | Source time in nanoseconds |
| `size` | `u64` | Payload size in bytes |
| `payload` | `byte[size]` | Serialized message |

Messages are contiguous. Each occupies `24 + size` bytes, including
messages with an empty payload. Their sizes sum to `raw_size`.

Example uncompressed body with one message (27 bytes, hexadecimal).

```text
69 00 00 00 00 00 00 00   publish_ts = 105
5a 00 00 00 00 00 00 00   source_ts  = 90
03 00 00 00 00 00 00 00   size       = 3
01 00 02                  payload
```
