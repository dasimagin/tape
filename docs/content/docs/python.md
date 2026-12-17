---
title: Python
weight: 3
---

Write one message to `/imu` and read it back from a new recording.

```sh
bazel build //py/examples:imu
bazel run //py/examples:imu -- "$(mktemp -d)/recording"
```

{{< example "imu.py" "python" >}}
