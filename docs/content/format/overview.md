---
title: Overview
weight: 1
url: /format/
description: How Tape maps topic descriptors and time ranges to message chunks.
---

A tape consists of three **append-only** files with a shared `uuid`.

- [`meta`](meta/) stores topics, per-topic compression, message types, optional schemas and
  optional [index segments](meta/#index-segment).
- [`index`](index/) maps each chunk's topic and time range to a byte
  range in `data`.
- [`data`](data/) stores timestamped messages in chunks. Each chunk
  contains messages from a single topic.

{{< tape-layout >}}

To plot `/imu`, the reader looks up topic `id` 7 in `meta` and locates
chunks A and B in `index`. It reads both chunks from `data` without
reading or decompressing the `/camera` chunk between them.

## File header

Generate one [UUIDv7](https://www.rfc-editor.org/rfc/rfc9562#section-5.7) per tape.
All three files start with the same 16 bytes in RFC byte order.
Readers also accept matching UUIDv4 headers from older recordings.

| Field | Bits | Value |
| --- | ---: | --- |
| `unix_ts_ms` | 48 | UUID creation time in Unix milliseconds, big-endian |
| `ver` | 4 | `7` |
| `rand_a` | 12 | Random bits |
| `var` | 2 | `0b10` |
| `rand_b` | 62 | Random bits |

UUID creation time is independent of `publish_ts` and `source_ts`.
UUIDs generated in the same millisecond have no guaranteed order.

```text
offset   0              16
meta     [ uuid:16 ]    [ record ] [ record ] ...
index    [ uuid:16 ]    [ entry  ] [ entry  ] ...
data     [ uuid:16 ]    [ chunk  ] [ chunk  ] ...
```

File offsets are absolute and include the header.

## Streaming

Writers append index entries in chunk order. A streaming reader can
deliver each chunk as soon as its entry arrives, without seeking or
waiting for index segments. The final [stop token](index/#stop-token)
in `index` signals the end of the recording.

## Resilience

Appending a complete, valid entry to `index` commits the chunk. Its
descriptors in `meta` and bytes in `data` must already be available.
After a writer crash, all committed chunks must remain readable without
rebuilding the index.
