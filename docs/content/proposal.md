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
