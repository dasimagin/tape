---
title: Index
weight: 3
url: /format/index/
description: How the temporal index locates chunks by topic and time.
---

Entries start after the 16-byte [file header](../#file-header).
Each entry describes one chunk of a single topic. It records the topic `id`,
the chunk's absolute offset and length in `data`, and the minimum and maximum
timestamp for each available timeline. Both timelines point to the same
bytes.

## Lookup by time

Readers use optional [index segments](../meta/#index-segment)
to select byte ranges in `index` for a given topic, timeline and time range.

Select a timeline and move the cursor. The highlighted rows show which
chunks a reader must inspect for an exact timestamp match.

{{< index-lookup >}}

At 100 ms, only chunk A covers publication time. A delayed sample in B
extends its source range back to 95 ms, so both chunks cover source time.
The reader checks individual timestamps in each candidate chunk. A range
match alone does not imply that a sample exists at that instant.

## Committing a chunk

1. Append any new type and topic descriptors to `meta`.
2. Append the complete chunk to `data`.
3. Append its entry to `index`. This entry commits the chunk.
4. Optionally append an index segment to `meta` for a run of committed
   entries from one topic.

An index entry is itself a commit record. No second commit in `meta`
is required. For durable commits, persist the descriptors and chunk
before making the index entry durable. A writer can batch these writes
as long as it preserves that ordering.

After a crash, readers ignore an incomplete final entry and any
unreferenced bytes at the end of `data`. A missing or incomplete index segment record
only increases the amount of `index` to scan.

The on-disk validity check remains open. One option is a fixed-size entry
with a trailing checksum. Length detects a short write, while a checksum
helps detect a torn write that still occupies the expected number of bytes.
