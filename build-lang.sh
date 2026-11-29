#!/bin/sh
# Build the Flint language front end and run the language test corpus.
set -eu

root=$(CDPATH= cd "$(dirname "$0")" && pwd)
build="$root/build"
exe="$build/flintc"

if [ -n "${CC:-}" ]; then
    compiler=$CC
else
    compiler=
    for candidate in cc gcc clang; do
        if command -v "$candidate" >/dev/null 2>&1; then
            compiler=$candidate
            break
        fi
    done
fi

if [ -z "$compiler" ]; then
    echo "No C compiler found. Install cc/gcc/clang or set CC." >&2
    exit 1
fi

mkdir -p "$build"
# shellcheck disable=SC2086
"$compiler" -std=c11 -O2 -Wall -Wextra -o "$exe" "$root"/src/*.c
echo "[flintc] front end built: $exe"
sh "$root/tests/lang/run.sh" "$exe"
sh "$root/tests/codegen/run.sh" "$exe" "$compiler"
