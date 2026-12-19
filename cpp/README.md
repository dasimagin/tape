# Tape for C++

The C++23 SDK wraps the C core and builds as a static library. Operations return
`std::expected<T, tape::Status>` and work with exceptions disabled.

## How to

The [writer](examples/writer.cpp) writes `Hello world` to `/hello` 100 times.
The [reader](examples/reader.cpp) reads the first one.
Run these commands from the Tape repository root.

```sh
bazel build //cpp:tape //cpp/examples:writer //cpp/examples:reader
recording="$(mktemp -d)/recording"
bazel run //cpp/examples:writer -- "$recording"
bazel run //cpp/examples:reader -- "$recording"
```

[Add Tape to your project](../README.md#use-tape-from-another-bazel-project).
Add `"@tape//cpp:tape"` to your target's `deps` and compile with
`-std=c++23`. Include `<tape/tape.h>` for the full SDK or individual headers
such as `<tape/reader.h>` and `<tape/writer.h>`.

## API

- Use `tape::Compression::Zstd` or `tape::Compression::Lz4` when registering
  a topic. Queries default to `tape::Timeline::Publish`. Select
  `tape::Timeline::Source` to filter by source time.
- `Writer::open(path)` creates a new recording directory. Register a type once
  and reuse its ID across topics. Call `close()` to observe write errors.
  The destructor closes an open writer on a best-effort basis.
- `Reader::open` maps a fixed snapshot on Linux and macOS. Reopen to see
  new commits. Each call to `topics()` or `types()` returns an independent
  copy of the requested descriptors.
- `Reader::query` selects all topics by default. Bounds are inclusive.
  Each query keeps its snapshot alive and iterates in recording order.
- `Query::next` returns an empty optional at the end of the snapshot.
  The payload is valid until the next call or destruction of the query.

## Input and output

A `Source` groups three `Input` objects for meta, index and data.
Each input exposes `size()` and `read(offset, buffer)` for random access.

`Writer::open(std::move(sink))` takes ownership of three sequential
`Output` objects in a `Sink`. Each write consumes the entire byte span
before returning. A stream that queues work must copy the bytes.
The core can flush after each chunk. A flush does not close the stream.

On success, the writer emits the stop token and calls `close()` on data,
meta and index, in that order. If finalization fails, the remaining streams
are destroyed without calling `close()`. Their destructors must release
resources without publishing incomplete output.
