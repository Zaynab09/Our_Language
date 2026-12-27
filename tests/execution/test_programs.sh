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

# Direct execution and bytecode-only execution must agree on the order of
# side effects as well as the result. All three assignment forms use the
# same seven arithmetic operators.
program "$examples/iteration.zy" 'created\nstarted\n10\nnil\n30\nfinished\nexhausted\n'
program "$examples/compound.zy" '[2, 9, 4] 15\n'
program "$here/programs/iteration_control.zy" 'true true\n10 nil 10\n40\nvalue 5\ndone 5\ndone 4\nvalue 3\ndone 3\ndone 2\nreturn\n4\n'
program "$here/programs/iteration_nested.zy" '[10, 90] [10, 90] [11, 90]\nnil nil\n'
program "$here/programs/iteration_fault.zy" '1 2\ncleaned\n' 'RuntimeError: stream fault at 4:9'
program "$here/programs/iteration_changed.zy" 'list remove error [10, 20] [10, 30]
list remove last error [10, 20, 30] [10, 20]
list append error [10] [10, 20, 10]
list insert error [10] [10, 10, 20]
list same length error [10] [10, 20]
map remove error ["a"] {"b": 2}
map add error ["a"] {"a": 1, "b": 2, "new": 0}
set remove error [1] {2}
set add error [1] {1, 2, 99}
list replace ok [10, 20, 7] [10, 20, 7]
list bad remove ok [10, 20] [10, 20]
map replace ok ["a", "b"] {"a": 9, "b": 9}
set same item ok [1, 2] {1, 2}
stop [10, 30]
next error
next error
10
30
40
' 'RuntimeError: '
program "$here/programs/iteration_async.zy" '[11]\ndone\n[12]\ndone\n42\n'
program "$here/programs/assignment_once.zy" 'target\nindex\nrhs\n[[7], []]\nreceiver\nrhs\n20\nindex error\nunchanged 20\n'
program "$here/programs/assignment_ops.zy" '15 15 15\n12 12 12\n24 24 24\n4 4 4\n1 1 1\n27 27 27\n13.5 13.5 13.5\n'
for op in ITER NEXT NEXT_OR_JUMP STREAM EMIT; do
    grep -Eq "[[:space:]]$op([[:space:]]|$)" "$tmp/iteration.asm"
done
for op in BUILD_LIST DUP2 GET_INDEX SET_INDEX GET_ATTR SET_ATTR; do
    grep -Eq "[[:space:]]$op([[:space:]]|$)" "$tmp/compound.asm"
done

program "$examples/types.zy" '5.0 15.0 255\nexpected a whole number\n'
program "$examples/vector.zy" '85\n'
grep -Fq 'vector[whole], count=3' "$tmp/vector.asm"
grep -Fq 'GET_INDEX' "$tmp/vector.asm"

# Exercise the published example itself, including the empty vector.
mkdir "$tmp/spec"
awk '
    { sub(/\r$/, "") }
    /^## / { section = ($0 ~ /^## 9[.] /) }
    section && /^```zyron$/ { code = 1; next }
    code && /^```$/ { closed = 1; exit }
    code { print }
    END { if (!closed) exit 1 }
' "$here/../../docs/LANGUAGE_SPEC.md" > "$tmp/spec/section9.zy" || {
    echo 'Missing ZYRON example in LANGUAGE_SPEC.md section 9' >&2
    exit 1
}
program "$tmp/spec/section9.zy" '10\n200\nAli\n85\nlist vector 0\n'
grep -Fq 'vector[whole], count=0' "$tmp/section9.asm"

program "$examples/collection_methods.zy" '[85, 100] 2\n85 true\nnil 0\ntrue 1\nfalse 0\n'
grep -Fq 'GET_ATTR' "$tmp/collection_methods.asm"
grep -Fq 'CALL' "$tmp/collection_methods.asm"
program "$here/programs/bound_collections.zy" 'callable 1\nreceiver\nkey\nok 0\n[1]\ntrue\n'
program "$here/programs/typed_vector.zy" 'vector 2 2.5 3.0\nwrong element type\n1.0\n'
grep -Fq 'CHECK_VECTOR' "$tmp/typed_vector.asm"
program "$here/programs/typed_bindings.zy" '1.0\nkept 3.0\n10 3.0\n1.0\n2.0\nstopped 2.0\nouter 4.0 7\nbad field\n'
program "$here/programs/typed_async.zy" '12.0 8.0\nbad parameter\ndone\n'
program "$here/programs/typed_failure.zy" '' 'TypeError: expected whole, got text'
grep -Eq 'CHECK_TYPE +3 +; real$' "$tmp/types.asm"
grep -Eq 'CHECK_TYPE +7 +; octet$' "$tmp/types.asm"
grep -Fq 'octet(255)' "$tmp/types.asm"

program "$examples/runes.zy" 'Z Ж € 🙂\ntrue false true\ntrue true \0134 \0047 "\nexpected rune\n'
grep -Fq 'rune(U+0000)' "$tmp/runes.asm"
grep -Fq 'rune(U+000A)' "$tmp/runes.asm"
grep -Fq 'rune(U+1F642)' "$tmp/runes.asm"
