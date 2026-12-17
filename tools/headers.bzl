"""Expose dependency headers to clang-tidy without building the libraries."""

load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")

def _headers_impl(ctx):
    files = depset([
        header
        for dep in ctx.attr.deps
        for header in dep[CcInfo].compilation_context.direct_public_headers
    ])
    return [DefaultInfo(files = files, runfiles = ctx.runfiles(transitive_files = files))]

headers = rule(
    implementation = _headers_impl,
    attrs = {"deps": attr.label_list(providers = [CcInfo])},
)
