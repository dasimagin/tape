# Tape for TypeScript

## How to

The [writer](examples/writer.mts) records one message on `/imu`.
The [reader](examples/reader.mts) reads it back.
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

The browser SDK uses the same C core as Python. Timestamps are unsigned
bigint values. Payloads and schemas are Uint8Array copies that remain valid
after close.

Reader.open takes the three files as Blobs. The reader loads meta and index
and requests only the file header and selected chunks from data. Query uses
inclusive time bounds and returns all matching messages in time order. Several
queries can run at the same time. Keep the files unchanged while reading.

Writer buffers output in memory. Close returns the complete recording as three
Blobs.
