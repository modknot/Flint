#!/bin/sh
# Run the Flint language v0.1 test corpus.
set -eu

root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
flintc=${1:-"$root/build/flintc"}

if [ ! -x "$flintc" ] && [ ! -f "$flintc" ]; then
    echo "flintc not found: $flintc" >&2
    exit 1
fi

passed=0
failed=0

run_check() {
    file=$1
    status=0
    output=$("$flintc" --check "$file" 2>&1) || status=$?
    if [ "$status" -ne 0 ]; then
        failed=$((failed + 1))
        printf '[FAIL] check %s\n%s\n' "$(basename "$file")" "$output"
    else
        passed=$((passed + 1))
        printf '[PASS] check %s\n' "$(basename "$file")"
    fi
}

run_fail() {
    file=$1
    expected_path=${file%.fl}.expected
    if [ ! -f "$expected_path" ]; then
        echo "missing expected file: $expected_path" >&2
        exit 1
    fi
    expected=$(cat "$expected_path")
    status=0
    output=$("$flintc" --check "$file" 2>&1) || status=$?
    case "$output" in
        *"$expected"*)
            matched=1
            ;;
        *)
            matched=0
            ;;
    esac
    if [ "$status" -ne 1 ] || [ "$matched" -ne 1 ]; then
        failed=$((failed + 1))
        printf '[FAIL] fail %s\n  expected: %s\n  output:   %s\n' \
            "$(basename "$file")" "$expected" "$output"
    else
        passed=$((passed + 1))
        printf '[PASS] fail %s\n' "$(basename "$file")"
    fi
}

for file in "$root"/tests/lang/check/*.fl; do
    [ -e "$file" ] || continue
    run_check "$file"
done

for file in "$root"/tests/lang/fail/*.fl; do
    [ -e "$file" ] || continue
    run_fail "$file"
done

printf '[lang] %d passed, %d failed\n' "$passed" "$failed"
if [ "$failed" -ne 0 ]; then
    exit 1
fi
