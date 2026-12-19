---
title: Rust
weight: 6
---

Write one message to `/imu` and read it back from a new recording.

```sh
bazel build //rust/examples:writer //rust/examples:reader
recording="$(mktemp -d)/recording"
bazel run //rust/examples:writer -- "$recording"
bazel run //rust/examples:reader -- "$recording"
```

## Writer

{{< example "rust/examples/writer.rs" "rust" >}}

## Reader

{{< example "rust/examples/reader.rs" "rust" >}}
