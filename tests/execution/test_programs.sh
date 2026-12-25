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
program "$examples/async_rescue.zy" 'starting\nvalue 41\ncaught\nfinished ok\nresult 42\n'
for op in ASYNC AWAIT ATTEMPT TRIGGER; do
    grep -Eq "[[:space:]]$op([[:space:]]|$)" "$tmp/async_rescue.asm"
done
program "$examples/async_cancel.zy" 'started\ntrue false\ncleanup done\ncancelled\nfinished\n'
program "$here/programs/async_signals.zy" 'bad await\ninvalid done\ncycle\nself done\ntrue false\nbefore start\nend\n'
program "$here/programs/async_closures.zy" 'A-one!! B-two!! global\n'
program "$here/programs/async_shared.zy" 'left caught\nleft done\nright caught\nright done\nlate caught\nlate done\nab ab\n'
program "$here/programs/async_cleanup.zy" 'child\ninner\ncaught\nouter\nanswer!\n1\n2\n'
program "$here/programs/async_cancelled.zy" '' 'CancelledError: awaited task cancelled at 5:1'
program "$here/programs/async_invalid.zy" 'cleanup\n' 'TypeError: await requires a compatible task at 2:5'
program "$here/programs/async_cycle.zy" '' 'RuntimeError: cyclic task dependency at 5:10'
program "$here/programs/async_replace.zy" 'cleanup\n' 'RuntimeError: replacement at 2:5'
program "$here/programs/async_rethrow.zy" 'cleanup\n' 'RuntimeError: original at 2:5'
program "$here/programs/async_unobserved.zy" 'scheduled\n' 'ZeroDivisionError'
program "$here/programs/async_many.zy" 'early\n1200 early\n'
program "$here/programs/async_cancel_rescue.zy" 'true\ninterrupted\nensure ok\nrecovered false\n'
program "$here/programs/async_meta.zy" 'create! Base\ncreate! Blocked\ncaught\nafter !\ntrue\n'
program "$here/programs/async_recover.zy" 'discarded temporaries\ninner\nouter\nresult 17\n'
