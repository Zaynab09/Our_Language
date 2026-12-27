#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/timeout.sh"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
bin=$1
cat > "$tmp/lifecycle.zy" <<'ZY'
async func tick():
    give "ok"

async func worker():
    attempt:
        show("started")
        await tick()
        show("unexpected")
    ensure:
        show("cleanup", await tick())

done = tick()
show(await done, cancel(done), await done)
early = worker()
show(cancel(early), cancel(early))
attempt:
    await early
rescue:
    show("early")
t = worker()
await tick()
show(cancel(t), cancel(t))
attempt:
    await t
rescue:
    show("caught")
attempt:
    await t
rescue:
    show("again")
ZY
echo 'show(cancel(5))' > "$tmp/invalid.zy"
cp "$(dirname "$0")/recover.zy" "$tmp/recover.zy"
check() {
    local name=$1 expected=$2 mode file status
    for mode in run exec; do
        file="$tmp/$name.zy"
        if [[ $mode == exec ]]; then
            zyron_run_limited 15 "$bin" compile "$file" -o "${file}bc"
            rm "$file"
            file="${file}bc"
        fi
        status=0
        zyron_run_limited 15 "$bin" "$mode" "$file" >"$tmp/out" 2>"$tmp/err" || status=$?
        cat "$tmp/out" "$tmp/err"
        if [[ $name == invalid ]]; then
            [[ $status == 1 && ! -s $tmp/out ]]
            grep -q '^TypeError:' "$tmp/err"
        else
            [[ $status == 0 && ! -s $tmp/err ]]
            diff -u <(printf '%s\n' "$expected") "$tmp/out"
        fi
        echo "PASS $name $mode"
    done
}
check lifecycle $'ok false ok\ntrue false\nearly\nstarted\ntrue false\ncleanup ok\ncaught\nagain'
check recover $'true\ninterrupted\nensure ok\nrecovered false'
check invalid ''
for args in '' '1, 2'; do
    echo "cancel($args)" > "$tmp/arity.zy"
    status=0
    zyron_run_limited 15 "$bin" compile "$tmp/arity.zy" -o "$tmp/arity.zybc" 2>"$tmp/err" || status=$?
    cat "$tmp/err"
    [[ $status == 1 ]]
    grep -q 'CompileError: cancel expects 1 argument' "$tmp/err"
done
