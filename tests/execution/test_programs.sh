#!/bin/sh
# Check the main interpreter and the persisted program with no source available.
set -eu
zyron=$1
here=$(CDPATH= cd "$(dirname "$0")" && pwd)
examples=$here/../../examples/execution
tmp=$(mktemp -d "${TMPDIR:-/tmp}/zyron-programs.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

check() {
    mode=$1
    path=$2
    status=0
    "$zyron" "$mode" "$path" > "$tmp/actual" 2> "$tmp/error" || status=$?
    if [ "$status" -ne "$expected_status" ] ||
       { [ -n "$pattern" ] && ! grep -Fq "$pattern" "$tmp/error"; } ||
       { [ -z "$pattern" ] && [ -s "$tmp/error" ]; }; then
        echo "$mode $path returned $status, expected $expected_status $pattern" >&2
        cat "$tmp/error" >&2
        exit 1
    fi
    diff -u "$tmp/expected" "$tmp/actual"
}

program() {
    name=$(basename "$1" .zy)
    printf '%b' "$2" > "$tmp/expected"
    pattern=${3:-}
    expected_status=0
    if [ -n "$pattern" ]; then expected_status=1; fi
    cp "$1" "$tmp/$name.zy"
    check run "$tmp/$name.zy"
    "$zyron" compile "$tmp/$name.zy" -o "$tmp/$name.zybc"
    rm "$tmp/$name.zy"
    "$zyron" disasm "$tmp/$name.zybc" > "$tmp/$name.asm"
    check exec "$tmp/$name.zybc"
}

program "$examples/closures.zy" '10 15\n'
program "$examples/attempt.zy" 'inner\ncaught\nouter\n42\n'
program "$examples/metaclasses.zy" 'Creating User\nCreating Admin\ntrue true\n'
