#!/bin/sh
# Compile Flint sources with the C backend, build the generated C, and run it.
set -u

root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
flintc=${1:-"$root/build/flintc"}
cc=${2:-${CC:-cc}}

if [ ! -x "$flintc" ] && [ ! -f "$flintc" ]; then
    echo "flintc not found: $flintc" >&2
    exit 1
fi

if ! command -v "$cc" >/dev/null 2>&1 && [ ! -x "$cc" ]; then
    echo "C compiler not found: $cc" >&2
    exit 1
fi

cases="$root/tests/codegen"
work="$root/build/codegen"
mkdir -p "$work"

passed=0
failed=0

for file in "$cases"/*.fl; do
    [ -e "$file" ] || continue
    name=$(basename "$file" .fl)
    expected_path="$cases/$name.exit"
    if [ ! -f "$expected_path" ]; then
        echo "missing expected exit file: $expected_path" >&2
        exit 1
    fi
    expected=$(cat "$expected_path")
    c_path="$work/$name.c"
    exe_path="$work/$name"

    status=0
    output=$("$flintc" --emit-c "$file" "$c_path" 2>&1) || status=$?
    if [ "$status" -ne 0 ]; then
        failed=$((failed + 1))
        printf '[FAIL] codegen %s (emit-c)\n%s\n' "$(basename "$file")" "$output"
        continue
    fi

    status=0
    output=$("$cc" -std=c11 -O2 -Wall -Wextra -o "$exe_path" "$c_path" 2>&1) || status=$?
    if [ "$status" -ne 0 ]; then
        failed=$((failed + 1))
        printf '[FAIL] codegen %s (cc)\n%s\n' "$(basename "$file")" "$output"
        continue
    fi

    status=0
    "$exe_path" >/dev/null 2>&1 || status=$?
    if [ "$status" -ne "$expected" ]; then
        failed=$((failed + 1))
        printf '[FAIL] codegen %s\n  expected exit %s, got %s\n' \
            "$(basename "$file")" "$expected" "$status"
    else
        passed=$((passed + 1))
        printf '[PASS] codegen %s\n' "$(basename "$file")"
    fi
done

printf '[codegen] %d passed, %d failed\n' "$passed" "$failed"
if [ "$failed" -ne 0 ]; then
    exit 1
fi
