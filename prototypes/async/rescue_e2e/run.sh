#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
bin=${1:-./build/zyron}
command -v "$bin" >/dev/null || { echo "Missing interpreter: $bin" >&2; exit 2; }
command -v timeout >/dev/null || { echo 'GNU timeout required' >&2; exit 2; }
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
failed=0
check() {
    local name=$1 expected=$2 error=${3:-} status=0
    cp "$here/$name.zy" "$tmp/$name.zy"
    timeout -k 2 10 "$bin" run "$tmp/$name.zy" </dev/null >"$tmp/out" 2>"$tmp/err" || status=$?
    local rc=0
    if ! timeout -k 2 10 "$bin" compile "$tmp/$name.zy" -o "$tmp/$name.zybc"; then
        echo "FAIL $name compile" >&2
        failed=$((failed+1))
        return
    fi
    rm "$tmp/$name.zy"
    timeout -k 2 10 "$bin" exec "$tmp/$name.zybc" </dev/null >"$tmp/bout" 2>"$tmp/berr" || rc=$?
    # exec includes the saved source name in module-level await frames.
    sed -i "s/^  at await in <module> $name[.]zy (/  at await in <module> (/" "$tmp/berr"
    if [[ $status != "$rc" ]] || ! diff -u "$tmp/out" "$tmp/bout" || ! diff -u "$tmp/err" "$tmp/berr"; then
        echo "FAIL $name bytecode mismatch" >&2
        failed=$((failed+1))
        return
    fi
    sed -i 's/\r$//' "$tmp/out" "$tmp/err"
    if diff -u <(printf '%s\n' "$expected") "$tmp/out" &&
       { if [[ -n $error ]]; then
             (( status == 1 )) && [[ $(head -n 1 "$tmp/err") == "$error" ]]
         else
             (( status == 0 )) && [[ ! -s $tmp/err ]]
         fi; }; then
        echo "PASS $name"
    else
        echo "FAIL $name (exit $status)" >&2
        cat "$tmp/err" >&2
        failed=$((failed+1))
    fi
}
check success $'42\ncleanup\n7'
check catch $'caught\ncleanup\n7'
check repeat $'caught\ncleanup\ncaught\ncleanup'
check preserve 'cleanup' 'RuntimeError: original_fault at 2:5'
check replace 'cleanup' 'RuntimeError: cleanup_fault at 13:9'
check cancel $'started\ntrue\ncleanup\ncaught\ndone'
check cancel_error 'true' 'CancelledError: awaited task cancelled at 6:1'
echo "Failed: $failed"
exit "$failed"
