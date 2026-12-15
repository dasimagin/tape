# Tape

<p align="center">
  <img src="docs/static/logo.svg" width="96" height="96" alt="Tape">
</p>

Tape is a high-performance log container for timestamped text and binary messages.
It combines text logs, 2D markers, and 3D markers in a single append-only recording.

See the [Tape documentation](https://dasimagin.github.io/tape/) for details.

## How to

Tape uses [Bazel](https://bazel.build/) as its build system.
Install [Bazelisk](https://github.com/bazelbuild/bazelisk)
to download and run the Bazel version pinned in [`.bazelversion`](.bazelversion).

**Build the documentation** from the repository root.

```sh
bazel build //docs:site
```

The generated site is in `bazel-bin/docs/site/`.

**Preview changes locally** with live reload.

```sh
bazel run //docs:serve
```
