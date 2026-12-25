#!/bin/sh
set -eu

zyron=${1:-build/zyron}
tmp=$(mktemp -d "${TMPDIR:-/tmp}/zyron-cli.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

expect_output() {
    printf '%s\n' "$1" > "$tmp/expected"
    shift
    "$zyron" "$@" > "$tmp/actual"
    diff -u "$tmp/expected" "$tmp/actual"
}

expect_error() {
    pattern=$1
    shift
    if "$zyron" "$@" > "$tmp/actual" 2> "$tmp/error"; then
        echo "Unexpected success: $*" >&2
        exit 1
    fi
    if [ -s "$tmp/actual" ] || ! grep -Fq "$pattern" "$tmp/error"; then
        echo "Expected failure containing '$pattern' and no output: $*" >&2
        cat "$tmp/actual" "$tmp/error" >&2
        exit 1
    fi
}

# The acceptance case must also work with the source file removed.
printf 'show(10 + 20)\n' > "$tmp/sum.zy"
expect_output 30 run "$tmp/sum.zy"
"$zyron" compile "$tmp/sum.zy"
rm "$tmp/sum.zy"
expect_output 30 exec "$tmp/sum.zybc"
"$zyron" disasm "$tmp/sum.zybc" > "$tmp/listing"
grep -Eq 'LOAD_CONST +0 +; 10$' "$tmp/listing"
grep -Eq 'LOAD_CONST +1 +; 20$' "$tmp/listing"
grep -Eq ' ADD$' "$tmp/listing"

cat > "$tmp/main.zy" <<'ZY'
func add(x, y):
    give x + y
total = add(10, 20)
show(total)
ZY
expect_output 30 run "$tmp/main.zy"
test ! -e "$tmp/main.zybc"
"$zyron" compile "$tmp/main.zy"
"$zyron" disasm "$tmp/main.zybc" > "$tmp/listing"
for opcode in LOAD_CONST ADD STORE LOAD CALL RETURN HALT; do
    grep -Eq "(^|[[:space:]])$opcode([[:space:]]|$)" "$tmp/listing"
done
expect_output 30 exec "$tmp/main.zybc"
"$zyron" compile "$tmp/main.zy" -o "$tmp/custom.zybc"
expect_output 30 exec "$tmp/custom.zybc"
expect_error 'Refusing to overwrite' compile "$tmp/main.zy" -o "$tmp/./main.zy"
expect_output 30 run "$tmp/main.zy"

# Damage the last instruction. Validation must reject it before show runs.
length=$(wc -c < "$tmp/custom.zybc")
printf '\377' | dd of="$tmp/custom.zybc" bs=1 seek="$((length - 1))" conv=notrunc 2>/dev/null
expect_error 'Error' exec "$tmp/custom.zybc"
expect_error 'Error' disasm "$tmp/custom.zybc"

cp "$tmp/main.zybc" "$tmp/previous"
printf 'x = 10\nshow(3 + )\n' > "$tmp/main.zy"
expect_error 'main.zy:2:' compile "$tmp/main.zy"
cmp "$tmp/main.zybc" "$tmp/previous"

mkdir "$tmp/lib"
printf 'show(10)\n' > "$tmp/shared.zy"
ln -s shared.zy "$tmp/alias.zy"
printf 'show(99)\n' > "$tmp/lib/shared.zy"
printf 'use shared\nshow(20)\n' > "$tmp/other.zy"
printf 'use shared\nshow(30)\n' > "$tmp/lib/extra.zy"
printf 'use shared\nfirst = shared\nuse shared\nuse alias\nuse other\nuse extra\nshow(first == shared, shared == alias)\n' > "$tmp/main.zy"
# Main and other share the same module. Extra imports its own sibling first.
expected='10
20
99
30
true true'
expect_output "$expected" run "$tmp/main.zy" -I "$tmp/lib"
"$zyron" compile "$tmp/main.zy"
expect_output "$expected" exec "$tmp/main.zybc" -I "$tmp/lib"

printf 'use missing\n' > "$tmp/main.zy"
expect_error "ImportError: module 'missing' not found" run "$tmp/main.zy"
printf 'use b\n' > "$tmp/a.zy"
printf 'use a\n' > "$tmp/b.zy"
expect_error 'a -> b -> a' run "$tmp/a.zy"
