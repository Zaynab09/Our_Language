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

expect_failure() {
    expected_output=$1
    pattern=$2
    shift 2
    status=0
    "$zyron" "$@" > "$tmp/actual" 2> "$tmp/error" || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "$pattern" "$tmp/error"; then
        echo "Expected exit 1 and '$pattern', got exit $status: $*" >&2
        cat "$tmp/error" >&2
        exit 1
    fi
    printf '%b' "$expected_output" > "$tmp/expected"
    diff -u "$tmp/expected" "$tmp/actual"
}

expect_error() {
    expect_failure '' "$@"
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

# Static type errors must identify the offending token and never create
# an output file. Replacing the source on each try exercises both commands.
bad_type() {
    printf '%b\n' "$1" > "$tmp/invalid.zy"
    expect_error "invalid.zy:$2" run "$tmp/invalid.zy"
    expect_error "invalid.zy:$2" compile "$tmp/invalid.zy"
    test ! -e "$tmp/invalid.zybc"
}
bad_type 'x: Whole = 1' "1:4: TypeError: unknown type 'Whole'"
bad_type 'x: whole = 1\nx: text = "bad"' "2:4: TypeError: conflicting type annotation 'text'"
bad_type 'x: real = "bad"' '1:11: TypeError: expected real, got text'
bad_type 'id: octet = 256' '1:13: OverflowError: octet literal out of range (0..255)'
bad_type 'b: octet = 5\nb += 1' '2:1: TypeError: expected octet, got whole'

# Count Unicode code points after a BOM or CRLF, including inside literals.
printf '\357\273\277%s\n' "show(\"Ж🙂\", '\\q')" > "$tmp/escape.zy"
expect_error 'escape.zy:1:14: CompileError: unknown escape' run "$tmp/escape.zy"
printf 'null\r\n%s\n' "show(\"Ж🙂\", '\\q')" > "$tmp/escape.zy"
expect_error 'escape.zy:2:14: CompileError: unknown escape' compile "$tmp/escape.zy"

# The parser lowers NAME updates to a read, operation and store.
printf 'x = 5\nx *= 2 + 3\nx += 5\nshow(x)\n' > "$tmp/assign.zy"
expect_output 30 run "$tmp/assign.zy"
"$zyron" compile "$tmp/assign.zy"
expect_output 30 exec "$tmp/assign.zybc"

# Capture an outer cell through a function which does not itself read it.
cat > "$tmp/closure.zy" <<'ZY'
func make(prefix):
    func inner(extra):
        func format(text):
            give prefix + extra + text
        give format
    prefix = prefix + "!"
    give inner
first = make("A")("-")
second = make("B")("+")
show(first("one"), second("two"))
ZY
expect_output 'A!-one B!+two' run "$tmp/closure.zy"
"$zyron" compile "$tmp/closure.zy"
rm "$tmp/closure.zy"
expect_output 'A!-one B!+two' exec "$tmp/closure.zybc"
"$zyron" disasm "$tmp/closure.zybc" > "$tmp/closure.asm"
for opcode in CAPTURE_LOCAL CAPTURE_OUTER LOAD_CAPTURE; do
    grep -Fq "$opcode" "$tmp/closure.asm"
done

# An inherited hook sets a class attribute. A failing hook preserves the
# original binding and transfers control to the declaration's rescue.
cat > "$tmp/meta.zy" <<'ZY'
blueprint Meta:
    func before_create(this, name):
        when name == "Bad":
            trigger "rejected"
    func after_create(this, cls):
        cls.ready = true
blueprint User(meta=Meta):
    null
blueprint Admin(User):
    null
Bad = "unchanged"
attempt:
    blueprint Bad(User):
        null
rescue:
    show(User.ready, Admin.ready, Bad)
ensure:
    show("finished")
ZY
expect_output 'true true unchanged
finished' run "$tmp/meta.zy"
"$zyron" compile "$tmp/meta.zy"
rm "$tmp/meta.zy"
expect_output 'true true unchanged
finished' exec "$tmp/meta.zybc"
"$zyron" disasm "$tmp/meta.zybc" > "$tmp/listing"
grep -Eq 'BUILD_CLASS +2 +; members=0, meta$' "$tmp/listing"
for opcode in GET_ATTR SET_ATTR ATTEMPT TRIGGER; do
    grep -Eq "(^|[[:space:]])$opcode([[:space:]]|$)" "$tmp/listing"
done

cat > "$tmp/trace.zy" <<'ZY'
func fail():
    give 1 / 0
blueprint Meta:
    func after_create(this, cls):
        fail()
blueprint User(meta=Meta):
    null
ZY
"$zyron" compile "$tmp/trace.zy"
rm "$tmp/trace.zy"
expect_error 'ZeroDivisionError' exec "$tmp/trace.zybc"
grep -Fq 'at fail+' "$tmp/error"
grep -Fq 'at after_create+' "$tmp/error"
grep -Fq 'blueprint User at 6:11' "$tmp/error"

# A rescued failure inside a hook must not leave a failed module cached
# or active. The next import must run it again, from the caller's directory.
mkdir "$tmp/hooks"
printf 'show("loading")\ntrigger "broken"\n' > "$tmp/hooks/broken.zy"
cat > "$tmp/retry.zy" <<'ZY'
blueprint Meta:
    func before_create(this, name):
        use broken
attempt:
    blueprint User(meta=Meta):
        null
rescue:
    show("caught")
attempt:
    use broken
rescue:
    show("retried")
ZY
expect_output 'loading
caught
loading
retried' run "$tmp/retry.zy" -I "$tmp/hooks"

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

printf 'null\n' > "$tmp/math_utils.zy"
printf 'use math_utils\nshow(math_utils.square(5))\n' > "$tmp/main.zy"
expect_error 'module exports' run "$tmp/main.zy"

printf 'use missing\n' > "$tmp/main.zy"
expect_error "ImportError: module 'missing' not found" run "$tmp/main.zy"
# Side effects before the cycle must happen exactly once, including in exec.
printf 'show(1)\nuse b\n' > "$tmp/a.zy"
printf 'show(2)\nuse a\n' > "$tmp/b.zy"
once='1\n2\n'
cycle='ImportError: cyclic import: a -> b -> a'
expect_failure "$once" "$cycle" run "$tmp/a.zy"
"$zyron" compile "$tmp/a.zy"
expect_failure "$once" "$cycle" exec "$tmp/a.zybc"
mkdir "$tmp/out"
"$zyron" compile "$tmp/a.zy" -o "$tmp/out/renamed.zybc"
expect_failure "$once" "$cycle" exec "$tmp/out/renamed.zybc" -I "$tmp"

# An unrelated a.zy beside the output wins over the root source in -I.
printf 'use a\n' > "$tmp/out/b.zy"
printf 'show(3)\n' > "$tmp/out/a.zy"
expect_output '1
3' exec "$tmp/out/renamed.zybc" -I "$tmp"

# Output names must not hide a different source module of the same name.
printf 'show(2)\n' > "$tmp/b.zy"
"$zyron" compile "$tmp/a.zy" -o "$tmp/b.zybc"
expect_output '1
2' exec "$tmp/b.zybc"

ln -s a.zy "$tmp/self.zy"
printf 'show(1)\nuse self\n' > "$tmp/a.zy"
"$zyron" compile "$tmp/a.zy"
expect_failure '1\n' 'ImportError: cyclic import: a -> a' exec "$tmp/a.zybc"

# input() returns one line of standard input as text, without the line break.
printf 'name = input()\nshow("hi", name)\nshow(input() + "!")\n' > "$tmp/input.zy"
printf 'Ali Vali\r\n\n' | "$zyron" run "$tmp/input.zy" > "$tmp/actual"
printf 'hi Ali Vali\n!\n' > "$tmp/expected"
diff -u "$tmp/expected" "$tmp/actual"
printf 'show(input())\n' > "$tmp/eof.zy"
expect_error 'nothing left to read' run "$tmp/eof.zy" < /dev/null
printf 'input(1)\n' > "$tmp/args.zy"
expect_error 'input() takes no arguments' run "$tmp/args.zy"
