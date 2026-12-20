---
title: Tape design proposal
layout: proposal
description: How Tape could store and query timestamped events on multiple timelines.
---

# Design proposal

## Motivation

Observability is essential for developing and debugging robotic systems and
other complex applications. It requires time-based logs that include 2D and 3D
visualizations, plots, events, text logs, and more. To store these logs, we
need a common, high-performance container format along with an SDK and
supporting tools.

## Requirements

- [ ] {{< requirement "Topic model" >}} Store messages grouped by topic. Each topic
  has a single message type.
- [ ] {{< requirement "Multiple timelines" >}} Tape is a time-based container with
  two fixed timelines:
  - [ ] `publish_ts` &mdash; message publication time (primary timeline).
  - [ ] `source_ts` &mdash; data generation time at the source.
  - [ ] Fast access to tape start and end times on either timeline.
- [ ] {{< requirement "Serialization" >}} Remain agnostic to the message serialization format.[^columnar]
- [ ] {{< requirement "Schema" >}} Allow writers to embed message schemas
  for self-contained recordings.
- [ ] {{< requirement "Metadata discovery" >}} Quick access to topics, schemas, and
  per-topic time ranges without scanning the entire tape.
- [ ] {{< requirement "Random access" >}} Low-latency random access by topic and time
  for local files and cloud storage.
- [ ] {{< requirement "Streaming" >}} Tape supports sequential processing of both
  complete and in-progress recordings:
  - [ ] Sequential reads and writes without seeking or knowing the final recording size.
  - [ ] Incremental message decoding while recording.
  - [ ] Memory usage independent of recording duration.
  - [ ] Explicit end-of-stream signal.
  - [ ] All committed data remain readable after a writer crash without recovery
    or index rebuilding.
- [ ] {{< requirement "Per-topic compression" >}} Lossless compression at the container
  level by topic (zstd or lz4), regardless of message format.
- [ ] {{< requirement "SDK bindings" >}} The core library can be easily wrapped for
  C++, Python and TypeScript.
- [ ] {{< requirement "Support" >}} Minimal dependencies and support for multiple
  operating systems. Recordings can be read directly in browsers.
- [ ] {{< requirement "Extensibility" >}} Allow new record kinds in `meta` and
  `index` without changing existing record layouts.

[^columnar]: Tape treats message payloads as opaque bytes, so it cannot split their fields into columns. Columnar storage can speed up queries that read only a few fields across many messages.

## Comparison

1. **[MCAP](https://foxglove.dev/blog/measuring-and-improving-mcap-performance)** is Foxglove's open-source container for robotics logs.
   A single file can hold timestamped messages in different formats, such as Protobuf and FlatBuffers.
2. **[Rerun RRD](https://rerun.io/docs/logging-and-ingestion/chunks-and-rrd/rrd-format)** is Rerun's native format for recordings and viewer layouts.
   It stores time-indexed data in Apache Arrow batches.
3. **[VRS](https://facebookresearch.github.io/vrs/docs/Overview/)** is Meta's format for recording camera, audio, and IMU streams.
   It was developed for early Quest prototypes and is also used by Project Aria.
4. **[Rosbag2 (SQLite3)](https://github.com/ros2/rosbag2)** pairs the ROS 2 recording and playback tool with its SQLite3 storage plugin.
   The plugin stores timestamped topic messages in a SQLite database.

| | MCAP | Rerun RRD | VRS | Rosbag2 (SQLite3) |
| :--- | :---: | :---: | :---: | :---: |
| Topic model | *Per channel*[^mcap] | *Per component*[^rerun] | *Per record format*[^vrs] | Yes |
| Multiple timelines | Yes[^mcap-time] | Yes | **No** | **No** |
| Serialization | Yes | *Arrow IPC only* | *VRS record layouts* | Yes |
| Schema | Yes | Yes | Yes | Yes |
| Metadata discovery | *File time range*[^ranges] | Yes | Yes | *Bag time range*[^ranges] |
| RA (local) | Yes | Yes[^rrd-footer] | Yes | Yes |
| Streaming (local) | Yes | Yes | *Header rewrites*[^vrs-header] | **No** |
| RA (cloud) | Yes | *Via Rerun Hub*[^hub] | *Custom backend* | **No** |
| Streaming (cloud) | *S3 reads via CLI* | *Via Rerun Hub*[^hub] | *Custom backend* | **No** |
| Resilience | *Recovery tool* | *Linear scan* | *Index rebuild* | *Resilient preset* |
| Per-topic compression | *Per chunk* | *Per chunk* | Yes | *File or message* |
| SDK bindings | *Separate SDKs*[^mcap-sdk] | *C++, Python* | *C++, Python* | *C++, Python* |
| Browser[^browser] | Yes | Yes | **No** | **No** |

[^mcap]: [MCAP](https://mcap.dev/spec#channel-op0x04) allows channels with different schemas to share a topic name.
[^rerun]: A [Rerun entity](https://rerun.io/docs/reference/types/components) can contain components of different types.
[^vrs]: A [VRS stream](https://facebookresearch.github.io/vrs/docs/RecordFormat/) can contain configuration, state, and data records, each with its own format.
[^mcap-time]: [MCAP](https://mcap.dev/spec) stores both publish and log time but indexes only log time.
[^ranges]: [MCAP](https://mcap.dev/spec) and [Rosbag2 (SQLite3)](https://github.com/ros2/rosbag2/blob/rolling/rosbag2_storage/include/rosbag2_storage/bag_metadata.hpp) store recording-wide time ranges in their metadata. Per-topic time ranges require additional queries.
[^rrd-footer]: The [Rerun Viewer](https://rerun.io/docs/viewer/performance/limit-ram) uses the RRD footer index for on-demand loading. Without it, the viewer reads the entire file.
[^vrs-header]: The [VRS writer](https://github.com/facebookresearch/vrs/blob/main/vrs/RecordFileWriter.h#L134-L141) can write data chunks sequentially but still updates the header and index in a separate file.
[^hub]: [Rerun Hub](https://rerun.io/docs/concepts/query-and-transform/oss-server) supports S3. The open-source catalog server registers local files only.
[^mcap-sdk]: [MCAP](https://github.com/foxglove/mcap) provides separate C++, Python and TypeScript implementations. Each maintains its own reader and writer.
[^browser]: Browser support means a first-party reader or viewer that opens recordings directly in the browser.

## Design choices

### C core

[{{< badge "SDK bindings" >}}](#req-sdk-bindings)
[{{< badge "Support" >}}](#req-support)

Implement the core library in C23 and expose a C API shared by all language
bindings. Compile the same core to WebAssembly for browser support.

Use a little-endian binary layout with fixed field offsets for fast decoding
of record headers into C structs.

### Metadata section

[{{< badge "Topic model" >}}](#req-topic-model)
[{{< badge "Serialization" >}}](#req-serialization)
[{{< badge "Schema" >}}](#req-schema)
[{{< badge "Metadata discovery" >}}](#req-metadata-discovery)

Store topic and type descriptors in a dedicated `meta` section. Each topic
references one message type, which specifies the encoding and optional schema.
Readers can discover topics and schemas without reading message payloads.

### Per-topic chunks and index

[{{< badge "Random access" >}}](#req-random-access)
[{{< badge "Multiple timelines" >}}](#req-multiple-timelines)
[{{< badge "Per-topic compression" >}}](#req-per-topic-compression)

Group messages by topic into chunks in `data`. For each chunk, store its topic,
time ranges on both timelines, and byte range in a separate `index` section.
Readers can fetch and decompress only the chunks that overlap a query.

Compress each chunk independently using the topic's codec. Messages of the
same type often share byte patterns, which can improve compression.

### Three append-only files

[{{< badge "Streaming" >}}](#req-streaming)
[{{< badge "Extensibility" >}}](#req-extensibility)

Store `meta`, `index`, and `data` in separate files so each can grow
independently. After the shared UUID header, `meta` and `index` each store
an append-only sequence of records. The `data` file stores a sequence of chunks.

Each `meta` record carries its kind and payload size. How to identify new
record kinds in the fixed-size `index` entries remains open.

Readers and writers can process all three sequentially without seeking
or knowing the final recording size.

Append an `index` entry to commit each chunk once its metadata and data are
available. Readers can decode committed chunks immediately, even after a
writer crash. A final stop token in `index` signals a clean shutdown.

### Two-level index

[{{< badge "Random access" >}}](#req-random-access)
[{{< badge "Multiple timelines" >}}](#req-multiple-timelines)

For large indexes, writers can add optional index segments to `meta`.
Each segment summarizes consecutive `index` entries for one topic, with
time ranges on both timelines. For each requested topic, readers check
matching segments and scan the tail after its last segment. Without
segments for that topic, readers start at the first entry.
