---
title: Go
weight: 4
---

Write one message to `/imu` and read it back from a new recording.

```sh
bazel build //go/examples:writer //go/examples:reader
recording="$(mktemp -d)/recording"
bazel run //go/examples:writer -- "$recording"
bazel run //go/examples:reader -- "$recording"
```

## Writer

{{< example "go/examples/writer/writer.go" "go" >}}

## Reader

{{< example "go/examples/reader/reader.go" "go" >}}
