# Tape for TypeScript

## How to

The [writer](examples/writer.mts) records one message on `/imu`.
The [reader](examples/reader.mts) reads it back.
Both require WebAssembly JavaScript Promise Integration (JSPI). The examples
run on Node.js 26. On Node.js 24.13.0, use `node --experimental-wasm-jspi`.
Run these commands from the Tape repository root.

```sh
bazel build //ts:tape //ts/examples:examples
recording="$(mktemp -d)/recording"
node bazel-bin/ts/examples/dist/writer.mjs "$recording"
node bazel-bin/ts/examples/dist/reader.mjs "$recording"
```

### Use with Bazel

[Add Tape to your project](../README.md#use-tape-from-another-bazel-project).
To run without cross-origin isolation, copy [zstd-wasm.patch](zstd-wasm.patch)
next to your root `BUILD.bazel` and add this to your root `MODULE.bazel`.

```starlark
single_version_override(
    module_name = "zstd",
    patches = ["//:zstd-wasm.patch"],
    patch_strip = 1,
)
```

Collect the browser files in your `BUILD.bazel`.

```starlark
filegroup(name = "web", srcs = ["@tape//ts:tape"])
```

Serve `tape.mjs`, `tape.d.mts`, `native.mjs` and `native.wasm` together.
Use `application/wasm` for the WebAssembly file.

## API

The browser SDK uses the same C core as Python. Timestamps and byte
offsets are unsigned bigint values. Payloads and schemas are Uint8Array copies
that remain valid after the next read, WASM memory growth or close.

Reader.open accepts meta and index as Blob or Uint8Array. Data can also
be an asynchronous range function taking a bigint offset and a byte count.
The reader loads meta, reads index in blocks and requests only the UUID
and selected chunks from data. JSPI suspends the core while waiting for
input. Messages are delivered in batches of up to 128 within a chunk.
Overlapping iterators use separate WASM instances and each loads metadata.
Read uses inclusive bounds and preserves write order.

Writer buffers output in memory. Flush commits pending chunks. Close returns
the complete recording as three Blobs. Keep the input files unchanged while
reading.
