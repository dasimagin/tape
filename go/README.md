# Tape for Go

## How to

The [writer](examples/writer/writer.go) records one message on `/imu`.
The [reader](examples/reader/reader.go) reads it back.
Run these commands from the Tape repository root.

```sh
bazel build //go:tape //go/examples:writer //go/examples:reader
recording="$(mktemp -d)/recording"
bazel run //go/examples:writer -- "$recording"
bazel run //go/examples:reader -- "$recording"
```

### Use with Bazel

[Add Tape to your project](../README.md#use-tape-from-another-bazel-project).
If needed, add the language rules to your `MODULE.bazel`.

```starlark
bazel_dep(name = "rules_go", version = "0.66.0")
```

Add `"@tape//go:tape"` to the `deps` of your `go_binary`.
See the [example target](examples/BUILD.bazel) for the local equivalent.

## API

Import `github.com/dasimagin/tape/go` as `tape`. Build with Bazel and cgo.
The C core owns the format, compression, indexing and query logic.

- Create requires a new directory. Nil options use 1 MiB chunks and
  256 entries per segment. Explicit zero message or segment limits disable
  those limits. Write accepts an optional source time, defaulting to publish time.
  Flush commits pending chunks. Close also appends the index stop token.
- Open maps the recording and defaults to a 256 MiB chunk body limit.
  Read returns a finite snapshot. A nil topic list selects all topics.
  Bounds are inclusive. A nil End leaves the upper bound open.
- Reopen the reader to see later commits. Messages own their payloads.
  Use handles from one goroutine at a time. Close each handle after use.
