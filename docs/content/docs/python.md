---
title: Python
weight: 3
---

Write one message to `/imu` and read it back from a new recording.

```sh
bazel build //py/examples:writer //py/examples:reader
recording="$(mktemp -d)/recording"
bazel run //py/examples:writer -- "$recording"
bazel run //py/examples:reader -- "$recording"
```

## Writer

{{< example "py/examples/writer.py" "python" >}}

## Reader

{{< example "py/examples/reader.py" "python" >}}
