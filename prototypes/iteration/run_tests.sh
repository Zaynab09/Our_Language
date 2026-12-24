#!/usr/bin/env bash
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
extract() {
    local ref=$1
    shift
    git archive "bundle/feature/$ref" -- "$@" | tar -xf - -C "$out"
}
extract collections include/collections src/collections
extract memory-gc include/memory src/memory prototypes/memory/collection_roots.{c,h}
extract value-object include/zyron src/runtime
extract classes prototypes/classes/classes.{c,h}

extract functions-closures include/zyron/{frame,suspend}.h src/vm/{frame,suspend}.c
stream=(src/runtime/generator.c "$out"/src/vm/{frame,suspend}.c)

mode=${1:-full}
if (( $# )); then shift; fi
iter=prototypes/iteration
flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Iinclude -Isrc/runtime -I"$out/include" "$@")
libs=("$out"/src/{collections,memory}/*.c)
# This suite uses only the value tag, constructors and zy_object_kind.
# Discard unused Value functions so their collection operations need not link.
"${CC:-cc}" "${flags[@]}" -ffunction-sections -fdata-sections -Wl,--gc-sections \
    "${stream[@]}" src/runtime/iterator.c "$iter/test_iterator.c" "$out/src/runtime/value.c" "${libs[@]}" -o "$out/native"
"$out/native"
"${CC:-cc}" "${flags[@]}" "$iter/generator.c" "$iter/test_generator.c" -o "$out/generator"
"$out/generator"
"${CC:-cc}" "${flags[@]}" -ffunction-sections -fdata-sections -Wl,--gc-sections \
    "${stream[@]}" src/runtime/iterator{,_value}.c "$iter/test_stream.c" \
    "$out/src/runtime/value.c" "${libs[@]}" -o "$out/stream"
"$out/stream"
[[ $mode != core ]] || exit 0
[[ $mode == full ]] || { echo 'Expected core or full' >&2; exit 2; }
# Check the public contract before building the boxed collection suite.
"${CC:-cc}" "${flags[@]}" -fsyntax-only src/runtime/iterator_value.c
"${CC:-cc}" "${flags[@]}" -I"$out/prototypes/memory" -I"$out/prototypes/classes" \
    "${stream[@]}" src/runtime/iterator.c src/runtime/iterator_value.c "$iter/test_iterator_value.c" \
    "$out/prototypes/memory/collection_roots.c" "$out/prototypes/classes/classes.c" \
    "$out"/src/runtime/*.c "${libs[@]}" -lm -o "$out/boxed"
"$out/boxed"
