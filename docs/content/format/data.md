---
title: Data
weight: 4
description: How Tape groups and compresses messages in per-topic chunks.
---

The `data` file stores chunks in write order. Each chunk holds messages
from one topic. Chunks from different topics can be interleaved.

```text
data     [ uuid:16 ][ /imu A ][ /camera ][ /imu B ]
chunk    [ header ][ body              ]
```

The proposed header records the topic `id`, message count, compression
codec and both stored and uncompressed sizes. The body holds timestamps
and serialized messages. Its exact byte layout is still open.

Compress each body independently with lz4 or zstd, or leave it uncompressed.
