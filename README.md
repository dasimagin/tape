[![CI](https://img.shields.io/github/actions/workflow/status/dasimagin/tape/ci.yml?branch=master&label=CI)](https://github.com/dasimagin/tape/actions/workflows/ci.yml)
[![Docs](https://img.shields.io/badge/Docs-GitHub%20Pages-blue)](https://dasimagin.github.io/tape/)

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/static/full_logo_dark.svg">
    <img src="docs/static/full_logo_light.svg" width="192" alt="Tape">
  </picture>
</p>

**Tape** is a high-performance time-based message container.
It combines binary and text logs in a single append-only recording.
See [docs](https://dasimagin.github.io/tape/) for details.

## How to

Install [bazelisk](https://github.com/bazelbuild/bazelisk) to build or run any target with
[bazel](https://bazel.build/).

### Build the C core

```sh
bazel build //core:tape
bazel test //core/...
```

Use `--config=asserts` to enable C assertions, even in optimized builds.
Use `--config=asan` for AddressSanitizer and `--config=ubsan` for
UndefinedBehaviorSanitizer. These flags can be combined.

```sh
bazel test --config=asserts --config=asan --config=ubsan //core/...
```

### Use Tape from another Bazel project

Clone Tape next to your project and add the following to your root
`MODULE.bazel`. Your C compiler must support C23.

```starlark
bazel_dep(name = "tape")
local_path_override(module_name = "tape", path = "../tape")
```

See the SDK examples for [Python](py/README.md), [Go](go/README.md),
[Rust](rust/README.md) and [TypeScript](ts/README.md).

### Format

Format C sources and headers in place.

```sh
bazel run //:format
```

Use `--diff` for files changed since `HEAD`, including staged and untracked
files. Use `--dry-run` to check formatting without editing files.

```sh
bazel run //:format -- --diff
bazel run //:format -- --dry-run
bazel run //:format -- --diff --dry-run
```

### Build and test everything

```sh
bazel build //...
bazel test //...
```

CI selects checks by changed paths. Code changes build all SDKs and run the
full test suite. A manual run selects all checks. Only `master` publishes
the site after the selected checks pass.

### Preview the documentation

Start the local server with live reload.

```sh
bazel run //docs:serve
```
