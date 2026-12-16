<p align="center">
  <img src="docs/static/logo.svg" width="96" height="96" alt="Tape">
</p>

**Tape** is a high-performance time-based log container.
It combines text logs, 2D markers, and 3D markers in a single append-only recording.
See [documentation](https://dasimagin.github.io/tape/) for details.

## How to

Tape uses [bazel](https://bazel.build/) as build system.
Install [bazelisk](https://github.com/bazelbuild/bazelisk) to download and run.

**Build the documentation** from the repository root.

```sh
bazel build //docs:site
```

The generated site is in `bazel-bin/docs/site/`.

**Preview changes locally** with live reload.

```sh
bazel run //docs:serve
```
