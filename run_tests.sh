#!/bin/bash
set -uo pipefail
cd "$(dirname "$0")"

output=$(mktemp)
trap 'rm -f "$output" "$output.ll"' EXIT
passed=0
failed=0

for source in tests/*.java; do
    name=${source%.java}
    arguments=()
    [ -f "$name.args" ] && mapfile -t arguments < "$name.args"
    if ./jucompiler < "$source" > "$output.ll" && lli "$output.ll" "${arguments[@]}" > "$output" && cmp -s "$output" "$name.out"; then
        passed=$((passed + 1))
    else
        failed=$((failed + 1))
        echo "FAILED $name"
    fi
done

echo "$passed passed, $failed failed"
[ "$failed" -eq 0 ]
