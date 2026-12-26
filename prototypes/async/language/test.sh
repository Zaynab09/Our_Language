#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
bin=${1:-"$here/../../../build/zyron-async"}
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
check() {
    local src="$tmp/$1.zy"
    cat > "$src"
    if [[ $2 == ok ]]; then
        printf '%s\n' "$3" > "$tmp/expected"
        "$bin" run "$src" > "$tmp/out"
        diff -u "$tmp/expected" "$tmp/out"
        "$bin" compile "$src" -o "$tmp/test.zybc"
        "$bin" exec "$tmp/test.zybc" > "$tmp/out"
        diff -u "$tmp/expected" "$tmp/out"
    else
        if "$bin" run "$src" > "$tmp/out" 2> "$tmp/err"; then exit 1; fi
        grep -Fq "$3" "$tmp/err" || { cat "$tmp/err"; exit 1; }
        if grep -Eq 'Sanitizer|runtime error:' "$tmp/err"; then exit 1; fi
    fi
    echo "PASS $1"
}
check nested ok 'start
10
20
saved 21
saved 41
62
21' <<'ZY'
async func twice(n):
    give n * 2

async func work(n):
    show(n)
    x = "saved"
    result = 1 + await twice(n)
    show(x, result)
    give result

a = work(10)
b = work(20)
show("start")
show(await a + await b)
show(await a)
ZY
check bad error 'await requires a task' <<'ZY'
show(await 42)
ZY
check sync error 'await in synchronous function' <<'ZY'
func f():
    give await 1
show(f())
ZY
check fault error 'ZeroDivisionError' <<'ZY'
async func fail():
    give 1 / 0
async func outer():
    give await fail()
show(await outer())
ZY
check cycle error 'await cycle' <<'ZY'
async func f():
    give await t
t = f()
show(await t)
ZY
check shared ok 'hello hello' <<'ZY'
async func f():
    give "hello"
async func g(t):
    give await t
t = f()
a = g(t)
b = g(t)
show(await a, await b)
ZY
check plain ok '30
120' <<'ZY'
func add(a, b):
    give a + b

func factorial(n):
    when n <= 1:
        give 1
    give n * factorial(n - 1)

show(add(10, 20))   >> 30
show(factorial(5))  >> 120
ZY
check orphan error 'ZeroDivisionError' <<'ZY'
async func bad():
    give 1 / 0
bad()
ZY
check chain ok '30' <<'ZY'
async func count(n):
    when n <= 0:
        give 0
    give 1 + await count(n - 1)
show(await count(30))
ZY
check syntax error 'expected func after async' <<'ZY'
async x = 2
ZY
check arity error 'expects 1 arguments' <<'ZY'
async func f(n):
    give n
show(await f())
ZY
check before_start ok 'true false' <<'ZY'
async func unused():
    show("unexpected")
t = unused()
show(cancel(t), cancel(t))
ZY
check cancelled error 'TaskError: cancelled' <<'ZY'
t = read_async()
cancel(t)
await t
ZY
check invalid_cancel error 'cancel requires a task' <<'ZY'
cancel(42)
ZY
check normal ok 'body
cleanup' <<'ZY'
attempt:
    show("body")
ensure:
    show("cleanup")
ZY
check nested_return ok 'inner
outer
answer' <<'ZY'
async func f():
    attempt:
        attempt:
            give "ans" + "wer"
        ensure:
            show("inner")
    ensure:
        show("outer")
show(await f())
ZY
check unwind error 'ZeroDivisionError' <<'ZY'
func fail():
    give 1 / 0
async func f():
    attempt:
        fail()
    ensure:
        await write_async("done")
await f()
ZY
test "$(cat "$tmp/out")" = done
check stop_cleanup ok 'done' <<'ZY'
until false:
    attempt:
        stop
    ensure:
        show("done")
ZY
check missing error 'expected ensure' <<'ZY'
attempt:
    show(1)
ZY
# Keep stdin open without sending any bytes. A blocking read would hang.
mkfifo "$tmp/pipe"
exec 8<>"$tmp/pipe"
cat > "$tmp/cancel.zy" <<'ZY'
async func worker():
    attempt:
        await read_async()
    ensure:
        await write_async("clean")
async func tick():
    give 1
t = worker()
await tick()
show(cancel(t), cancel(t))
ZY
timeout 5 "$bin" run "$tmp/cancel.zy" <&8 > "$tmp/out"
diff -u <(printf 'true false\nclean') "$tmp/out"
exec 8>&-
echo 'PASS cancel_read'
cat > "$tmp/io.zy" <<'ZY'
a = read_async()
b = read_async()
show(await a, await b)
show(await read_async())
show(await write_async("hello"))
ZY
"$bin" compile "$tmp/io.zy" -o "$tmp/io.zybc"
for mode in run exec; do
    ext=zy
    if [[ $mode == exec ]]; then ext=zybc; fi
    printf 'Салом\nмир' | timeout 5 "$bin" "$mode" "$tmp/io.$ext" > "$tmp/out"
    diff -u <(printf 'Салом мир\nnil\nhello5\n') "$tmp/out"
done
echo 'PASS io'
