# Tape for TypeScript

Build with `bazel build -c opt //ts:tape`. Serve the files from
`bazel-bin/ts/dist/` together, with application/wasm for the WASM file.

The browser SDK uses the same C core as Python and Go. Timestamps and byte
offsets are unsigned bigint values. Payloads and schemas are Uint8Array copies
that remain valid after the next read, WASM memory growth or close.

```ts
import { Reader, Writer, Compression } from "./tape.mjs";

const writer = await Writer.create();
const imu = writer.addTopic("/imu", "robot.Imu", { compression: Compression.ZSTD });
writer.write(imu, new Uint8Array([1, 2]), 100n, 80n);
const files = writer.close();

const reader = await Reader.open(files);
try {
    for await (const message of reader.read({ topics: ["/imu"], start: 90n })) {
        console.log(message.publishTs, message.payload);
    }
} finally {
    reader.close();
}
```

Reader.open accepts meta and index as Blob or Uint8Array. Data can also
be an asynchronous range function taking a bigint offset and a byte count.
Only the UUID and selected chunks are requested from data. Meta and index
must fit in WASM memory. Read uses inclusive bounds and preserves write order.

Writer buffers output in memory. Flush commits chunks and snapshot returns
the visible files as Blobs. Close adds the stop token. Stream takes a callback
returning a fresh snapshot and follows index growth until stop or cancellation
with AbortSignal. The initial reader stays fixed.
