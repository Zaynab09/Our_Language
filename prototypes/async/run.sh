#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT

# Only import source trees, never merge other branches into the async PR.
frames=b91a0952993f917bf01fa0b0a4f57bd2076085de
memory=f856e5b625a9c7c9f74154a08d54037cd2d74312
ast=0f6d8d20e867a73d6c19c710c1390b9c1d768805
git archive "$frames" include/zyron src/vm src/runtime src/compiler tests | tar -x -C "$out"
git archive "$memory" include/memory src/memory tests/memory | tar -x -C "$out"


cc=${CC:-cc}
flags=(-std=c17 -Wall -Wextra -Werror -pedantic -I"$out/include")
async=prototypes/async
mem=("$out"/src/memory/*.c)
vm=("$out"/src/vm/*.c)
build_test() {
    local name=$1
    shift
    "$cc" "${flags[@]}" "$@" -o "$out/$name.exe"
    "$out/$name.exe"
}

build_test async "$async/async.c" "$async/test_async.c"
integration=("$async/async.c" "$async/async_frame.c" "$async/test_async_frame.c"
             "${vm[@]}" "${mem[@]}")
build_test integration "${integration[@]}"
if [[ ${1:-} == --all ]]; then
    git archive "$ast" prototypes/ast | tar -x -C "$out"
    build_test memory "${mem[@]}" "$out"/tests/memory/*.c
    for test in "$out"/tests/test_*.c; do
        build_test "$(basename "$test" .c)" -I"$out/prototypes/ast" "$test" \
            "${vm[@]}" "${mem[@]}" "$out"/src/{runtime,compiler}/*.c "$out/prototypes/ast/ast.c"
    done
    build_test sanitized -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -fno-omit-frame-pointer -no-pie "${integration[@]}"
fi
