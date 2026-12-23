---
title: TypeScript
weight: 5
---

Write one message to `/imu` and read it back from a new recording.
The SDK requires WebAssembly JavaScript Promise Integration (JSPI).
The examples use Node.js 26 to save and load the three files.
On Node.js 24.13.0, use `node --experimental-wasm-jspi`.

```sh
bazel build //ts/examples:examples
recording="$(mktemp -d)/recording"
node bazel-bin/ts/examples/dist/writer.mjs "$recording"
node bazel-bin/ts/examples/dist/reader.mjs "$recording"
```

## Writer

{{< example "ts/examples/writer.mts" "typescript" >}}

## Reader

{{< example "ts/examples/reader.mts" "typescript" >}}

## Node.js file helpers

{{< example "ts/examples/files.mjs" "javascript" >}}
