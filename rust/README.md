# Tape for Rust

## How to

The [writer](examples/writer.rs) records one message on `/imu`.
The [reader](examples/reader.rs) reads it back.
Run these commands from the Tape repository root.

```sh
bazel build //rust:tape //rust/examples:writer //rust/examples:reader
recording="$(mktemp -d)/recording"
bazel run //rust/examples:writer -- "$recording"
bazel run //rust/examples:reader -- "$recording"
```

### Use with Bazel

[Add Tape to your project](../README.md#use-tape-from-another-bazel-project).
If needed, add the language rules to your `MODULE.bazel`.

```starlark
bazel_dep(name = "rules_rust", version = "0.75.0")
```

Add `"@tape//rust:tape"` to the `deps` of your `rust_binary`.
See the [example target](examples/BUILD.bazel) for the local equivalent.

## API

The Rust API owns file I/O and wraps the C core for serialization, compression
and queries. It requires no Cargo dependencies.

- Create a fresh directory with a UUIDv7 from `tape::generate_uuid()`. Call `close` to
  observe flush errors. Dropping the writer closes it on a best-effort basis.
- Open a snapshot of the index and metadata. Queries read matching chunks
  from the data file on demand. Time bounds are inclusive.
- Each message borrows its payload from the query until the next read.
  Copy it with `to_vec()` to retain it.

Use `None` to select all topics. The default body limit is 256 MiB per chunk.
Use `Reader::open_with_limit` to change it. Reopen the reader to see later
commits. Check `reader.finished()` for a clean end of recording.
