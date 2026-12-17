---
title: TypeScript
weight: 5
---

Write one message to `/imu` and read it back in memory using Node.js.

```sh
bazel build //ts/examples:imu
node bazel-bin/ts/examples/imu.mjs
```

{{< example "imu.mts" "typescript" >}}
