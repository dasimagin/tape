"""Run Bazel's LLVM tools on the C sources in the workspace."""

import argparse
import os
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("formatter", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--tidy", type=Path)
    parser.add_argument("--headers", nargs="+", type=Path)
    args = parser.parse_args()

    root = Path(os.environ["BUILD_WORKSPACE_DIRECTORY"])
    sources = sorted((root / "core").rglob("*.c"))
    headers = sorted((root / "core").rglob("*.h"))
    flags = ["--dry-run", "--Werror"] if args.check else ["-i"]
    result = subprocess.run([args.formatter, *flags, *sources, *headers, root / "ts/bridge.c"])
    if not args.tidy:
        return result.returncode

    includes = sorted({p.absolute().parent for p in args.headers})
    options = ["-std=c23", "-I.", "-Icore/include", *[f"-isystem{p}" for p in includes]]
    if sys.platform == "darwin":
        sdk = subprocess.check_output(["xcrun", "--show-sdk-path"], text=True).strip()
        options.extend(["-isysroot", sdk])
    tidy = subprocess.run([args.tidy.resolve(), "--header-filter=.*/core/.*", *sources,
                           "--", *options], cwd=root)
    return result.returncode or tidy.returncode


if __name__ == "__main__":
    sys.exit(main())
