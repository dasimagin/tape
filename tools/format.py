import argparse
import os
from pathlib import Path
import subprocess


def git_files(*args):
    output = subprocess.check_output(["git", *args, "-z", "--", "*.c", "*.h"])
    return {Path(os.fsdecode(name)) for name in output.split(b"\0") if name}


def main():
    parser = argparse.ArgumentParser(description="Format C sources and headers.")
    parser.add_argument("formatter", type=Path, help=argparse.SUPPRESS)
    parser.add_argument(
        "--diff", action="store_true", help="Only changed and untracked files."
    )
    parser.add_argument(
        "--dry-run", action="store_true", help="Check without editing files."
    )
    args = parser.parse_args()

    formatter = args.formatter.absolute()
    os.chdir(os.environ["BUILD_WORKSPACE_DIRECTORY"])
    files = git_files("ls-files", "--others", "--exclude-standard")
    if args.diff:
        files.update(git_files("diff", "--name-only", "--no-renames", "HEAD"))
    else:
        files.update(git_files("ls-files", "--cached"))

    sources = sorted(f for f in files if not f.is_symlink() and f.is_file())
    if not sources:
        return 0

    flags = ["--dry-run", "--Werror"] if args.dry_run else ["-i"]
    return subprocess.call(
        [formatter, "--style=file:.clang-format", *flags, "--", *sources]
    )


if __name__ == "__main__":
    raise SystemExit(main())
