[![Build](https://img.shields.io/github/actions/workflow/status/dasimagin/tape/build.yml?branch=master&label=Build)](https://github.com/dasimagin/tape/actions/workflows/build.yml)
[![Test](https://img.shields.io/github/actions/workflow/status/dasimagin/tape/test.yml?branch=master&label=Test)](https://github.com/dasimagin/tape/actions/workflows/test.yml)
[![Documentation build](https://img.shields.io/github/actions/workflow/status/dasimagin/tape/docs.yml?branch=master&label=Docs)](https://github.com/dasimagin/tape/actions/workflows/docs.yml)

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

Tape uses [bazel](https://bazel.build/) as build system.
Install [bazelisk](https://github.com/bazelbuild/bazelisk) to run commands below.

**Preview changes locally** with live reload.

```sh
bazel run //docs:serve
```
