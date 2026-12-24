#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT

frames=7266e88b5145e3db9e50b7da92baeecd0742f0e5
memory=807641a51055bb7c88bfdaf374813d1160886614
values=6367f173a516ce7a61bc91e13d6786efc5e1b7d3
ast=0f6d8d20e867a73d6c19c710c1390b9c1d768805
iteration=98278d4f2680645c6307f67c8f10d767061081b2
extract() {
    git archive "$@" | tar -x -C "$out"
}
# Compile all modules against one version of value.h, including conversion support.
extract "$frames" include/zyron src/vm src/runtime src/compiler tests ':!include/zyron/value.h'
extract "$memory" include/memory src/memory tests/memory prototypes/memory
extract "$values" include/zyron src/runtime tests/value
cc=${CC:-cc}
async=prototypes/async
flags=(-std=c17 -Wall -Wextra -Werror -pedantic -I"$out/include" -I"$async" -I"$out/prototypes/memory")
mem=("$out"/src/memory/*.c)
vm=("$out"/src/vm/*.c)
values_src=("$out"/src/runtime/{conversion,number,operations,text,type,value}.c)
roots="$out/prototypes/memory/runtime_roots.c"
build_test() {
    local name=$1
    shift
    "$cc" "${flags[@]}" "$@" -lm -o "$out/$name.exe"
    "$out/$name.exe"
}

build_test async "$async/async.c" "$async/test_async.c"
integration=("$async/async.c" "$async/async_frame.c" "$async/test_async_frame.c"
             "$roots" "${vm[@]}" "${mem[@]}" "${values_src[@]}")
build_test integration "${integration[@]}"
if [[ ${1:-} == --all ]]; then
    extract "$ast" prototypes/ast
    extract "$iteration" prototypes/iteration
    build_test memory "${mem[@]}" "$out"/tests/memory/*.c
    build_test values "${values_src[@]}" "${mem[@]}" "$out"/tests/value/*.c
    build_test roots -I"$out/prototypes/iteration" "$out/prototypes/iteration/iterator.c" \
        "$async/async.c" "$roots" "$out/tests/memory/tracker.c" \
        "$out/tests/memory/integration/test_runtime_roots.c" \
        "${vm[@]}" "${mem[@]}" "$out/src/runtime/closure.c"
    for test in "$out"/tests/test_*.c; do
        build_test "$(basename "$test" .c)" -I"$out/prototypes/ast" "$test" \
            "${vm[@]}" "${mem[@]}" "$out"/src/{runtime,compiler}/*.c "$out/prototypes/ast/ast.c"
    done
    build_test sanitized -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -fno-omit-frame-pointer -no-pie "${integration[@]}"
fi
