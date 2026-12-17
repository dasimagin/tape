---
title: Go
weight: 4
---

Write one message to `/imu` and read it back from a new recording.

```sh
bazel build //go/examples:imu
bazel run //go/examples:imu -- "$(mktemp -d)/recording"
```

{{< example "imu.go" "go" >}}
