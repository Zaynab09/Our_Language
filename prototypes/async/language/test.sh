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
