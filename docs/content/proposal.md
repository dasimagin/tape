---
title: Tape design proposal
layout: proposal
description: How Tape could store and query timestamped events on multiple timelines.
---

# Design proposal

## Motivation

Data visualization is a crucial part of development and debugging in robotics
and similar domains. It requires time-based logs that include 2D and 3D
visualizations, plots, events, text logs, and more. To store these logs, we
need a common, high-performance container format along with an SDK and
supporting tools.

## Requirements

1. {{< requirement "Topic model" >}} Store stamped messages, with a single message type per topic.
2. {{< requirement "Multiple timelines" >}} Use publication time (`publish_ts`) as the primary
   timeline and support others, such as source time (`source_ts`).
3. {{< requirement "Serialization" >}} Support multiple message serialization formats.
4. {{< requirement "Embedded schemas" >}} Allow writers to embed message schemas
   for self-contained recordings.
5. {{< requirement "Fast discovery" >}} Quick access to topics, schemas, and
   per-topic time ranges without scanning the entire tape.
6. {{< requirement "Random access" >}} Low-latency random access by topic and time
   for local files and cloud storage.
7. {{< requirement "Streaming" >}} Sequential reading and writing of message streams
   without seeking, including streaming to and from S3.
8. {{< requirement "Resilience" >}} All committed data remain immediately
   accessible after a writer crash, without recovery or index rebuilding.
9. {{< requirement "Per-topic compression" >}} Lossless compression at the container
   level by topic (zstd or lz4), regardless of message format.
10. {{< requirement "SDK bindings" >}} The core library can be easily wrapped for
    C++, Python, Go and TypeScript.
11. {{< requirement "Support" >}} Minimal dependencies and support for multiple
    operating systems. Recordings can be read directly in browsers.

## Comparison

1. **[MCAP](https://foxglove.dev/blog/measuring-and-improving-mcap-performance)** is Foxglove's open-source container for robotics logs.
   A single file can hold timestamped messages in different formats, such as Protobuf and FlatBuffers.
2. **[Rerun RRD](https://rerun.io/docs/logging-and-ingestion/chunks-and-rrd/rrd-format)** is Rerun's native format for recordings and viewer layouts.
   It stores time-indexed data in Apache Arrow batches.
3. **[VRS](https://facebookresearch.github.io/vrs/docs/Overview/)** is Meta's format for recording camera, audio, and IMU streams.
   It was developed for early Quest prototypes and is also used by Project Aria.
4. **[Rosbag2 (SQLite3)](https://github.com/ros2/rosbag2)** pairs the ROS 2 recording and playback tool with its SQLite3 storage plugin.
   The plugin stores timestamped topic messages in a SQLite database.

{{< comparison >}}

| | MCAP | Rerun RRD | VRS | Rosbag2 (SQLite3) |
| :--- | :---: | :---: | :---: | :---: |
| Topic model | *Per channel*[^mcap] | *Per component*[^rerun] | *Per record format*[^vrs] | Yes |
| Multiple timelines | Yes[^mcap-time] | Yes | **No** | **No** |
| Serialization | Yes | *Arrow IPC only* | *VRS record layouts* | Yes |
| Embedded schemas | Yes | Yes | Yes | Yes |
| Fast discovery | *File time range*[^ranges] | Yes | Yes | *Bag time range*[^ranges] |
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
[^mcap-sdk]: [MCAP](https://github.com/foxglove/mcap) provides separate C++, Python, Go and TypeScript implementations. Each maintains its own reader and writer.
[^browser]: Browser support means a first-party reader or viewer that opens recordings directly in the browser.

{{< /comparison >}}
