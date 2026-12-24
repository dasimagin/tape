---
title: Overview
weight: 1
url: /format/
description: How Tape maps topic descriptors and time ranges to message chunks.
---

The binary format may change between `0.x.x` releases.

A tape consists of three **append-only** files with a shared `uuid`.
Open the recording after the writer closes successfully. Keep all three
files unchanged while reading.

- [`meta`](meta/) stores topics, per-topic compression, message types and optional schemas.
- [`index`](index/) maps each chunk's topic and time range to a byte
  range in `data`.
- [`data`](data/) stores timestamped messages in chunks. Each chunk
  contains messages from a single topic.

All integers are unsigned and little-endian unless stated otherwise.

{{< tape-layout >}}

To plot `/imu`, the reader looks up topic `id` 7 in `meta` and locates
chunks A and B in `index`. It reads both chunks from `data` without
reading or decompressing the `/camera` chunk between them.

## File header

Each file starts with a 32-byte header.

| Field | Type | Meaning |
| --- | --- | --- |
| `magic` | `byte[12]` | File type |
| `version` | `u32` | Format version |
| `uuid` | `byte[16]` | Recording identifier shared by all three files |

| File | `magic` | Bytes |
| --- | --- | --- |
| `meta` | `\x89TAPE_META\r\n` | `89 54 41 50 45 5f 4d 45 54 41 0d 0a` |
| `index` | `\x89TAPE_INDX\r\n` | `89 54 41 50 45 5f 49 4e 44 58 0d 0a` |
| `data` | `\x89TAPE_DATA\r\n` | `89 54 41 50 45 5f 44 41 54 41 0d 0a` |

Only incompatible changes increment `version`. Adding a
[record kind](meta/#binary-layout) to `meta` is compatible if readers can
safely ignore it. Readers reject files with an unexpected `magic`, an unknown
`version` or different `uuid` values.

### UUID

Generate one [UUIDv7](https://www.rfc-editor.org/rfc/rfc9562#section-5.7) per tape
and store it in RFC byte order.

| Field | Bits | Value |
| --- | ---: | --- |
| `unix_ts_ms` | 48 | UUID creation time in Unix milliseconds, big-endian |
| `ver` | 4 | `7` |
| `rand_a` | 12 | Random bits |
| `var` | 2 | `0b10` |
| `rand_b` | 62 | Random bits |

UUID creation time is independent of `publish_ts` and `source_ts`.
UUIDs generated in the same millisecond have no guaranteed order.

### File layout

```text
offset   0               32
meta     [ header:32 ]   [ record ] [ record ] ...
index    [ header:32 ]   [ entry  ] [ entry  ] ...
data     [ header:32 ]   [ chunk  ] [ chunk  ] ...
```

File offsets are absolute and include the header.
