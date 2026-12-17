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
See [documentation](https://dasimagin.github.io/tape/) for details.

## How to

Install [Bazelisk](https://github.com/bazelbuild/bazelisk) to run
[Bazel](https://bazel.build/). On macOS ARM64 and Linux x86_64 or ARM64,
Bazel uses [LLVM Lite](https://github.com/dasimagin/bazel-common#llvm-lite)
for Clang and clang-format.

### Build the C core

```sh
bazel build //core:tape
bazel test //core/...
```

### Use Tape from another Bazel project

Clone Tape next to your project and add the following to your root
`MODULE.bazel`. Bazel only applies overrides from the root module.

```starlark
bazel_dep(name = "tape")
local_path_override(module_name = "tape", path = "../tape")

git_override(
    module_name = "llvm_lite",
    remote = "https://github.com/dasimagin/bazel-common.git",
    tag = "llvm-lite-bazel-v0.1.0",
    strip_prefix = "llvm_lite",
)
```

See the SDK examples for [Python](py/README.md), [Go](go/README.md),
[Rust](rust/README.md) and [TypeScript](ts/README.md).

### Format and lint

Format the C core, its tests and the WebAssembly bridge in place.

```sh
bazel run //:format
```

Run all lint checks with `//:lint` or just the C formatting check with
`//:clang_format_test`. Both commands leave files unchanged.

```sh
bazel test //:lint
bazel test //:clang_format_test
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
