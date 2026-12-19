# Tape for C++

The header-only C++23 SDK wraps the C core. Operations return
`std::expected<T, tape::Status>` and work with exceptions disabled.

## How to

The [example](examples/imu.cpp) writes one message and reads it back.
Run these commands from the Tape repository root.

```sh
bazel build //cpp:tape //cpp/examples:imu
bazel run //cpp/examples:imu -- "$(mktemp -d)/recording"
```

[Add Tape to your project](../README.md#use-tape-from-another-bazel-project).
Add `"@tape//cpp:tape"` to your target's `deps` and compile with
`-std=c++23`. Include `<tape/tape.h>` for the full SDK or individual headers
such as `<tape/reader.h>` and `<tape/writer.h>`.

## API

- Use `tape::Compression::Zstd` or `tape::Compression::Lz4` when registering
  a topic. Queries default to `tape::Timeline::Publish`. Select
  `tape::Timeline::Source` to filter by source time.
- `Writer::create(path)` creates a new recording directory. Register a type once
  and reuse its ID across topics. Call `close()` to observe write errors.
  The destructor closes an open writer on a best-effort basis.
- `Reader::open` maps a fixed snapshot on Linux and macOS. Reopen to see
  new commits. Topic and type views borrow storage from the reader.
- `Reader::query` selects all topics by default. Bounds are inclusive.
  Each query keeps its snapshot alive and iterates in recording order.
- `Query::next` returns an empty optional at the end of the snapshot.
  The payload is valid until the next call or destruction of the query.
