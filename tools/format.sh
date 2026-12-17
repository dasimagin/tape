#!/usr/bin/env bash
set -euo pipefail

formatter="$PWD/$1"
shift
flags=(-i)
if [[ ${!#} == --check ]]; then
    flags=(--dry-run --Werror)
    set -- "${@:1:$#-1}"
fi

cd "$BUILD_WORKSPACE_DIRECTORY"
exec "$formatter" --style=file:.clang-format "${flags[@]}" -- "$@"
