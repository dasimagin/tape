---
title: Rust
weight: 6
---

Write one message to `/imu` and read it back from a new recording.

```sh
bazel build //rust/examples:imu
bazel run //rust/examples:imu -- "$(mktemp -d)/recording"
```

{{< example "imu.rs" "rust" >}}
