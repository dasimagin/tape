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
[Bazel](https://bazel.build/). Bazel provides clang-format and clang-tidy.

**Format and check C code.** Both commands cover the C core and the WebAssembly
bridge. Static analysis runs on the core and its tests.

```sh
bazel run //:format
bazel run //:lint
```

Use `bazel run //:format -- --check` to check formatting without editing files.

**Build and test.**

```sh
bazel build //...
bazel test //...
```

CI selects checks by changed paths. Code changes build all SDKs and run the
full test suite. A manual run selects all checks. Only `master` publishes
the site after the selected checks pass.

**Preview changes locally** with live reload.

```sh
bazel run //docs:serve
```
