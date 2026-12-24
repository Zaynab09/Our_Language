#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow)
usage() {
    echo "Usage: bash tests/memory/integration.sh [release|sanitize] [all|pr2]" >&2
    exit 2
}
scope=${2:-all}
[[ $# -le 2 && ( $scope == all || $scope == pr2 ) ]] || usage
case "${1:-release}" in
    release) flags+=(-O2) ;;
    sanitize) flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
                       -fno-sanitize-recover=all) ;;
    *) usage ;;
esac

# Extract only reviewed files at fixed revisions. Never switch branches,
# modify the working tree or require the prototypes to be merged.
extract_revision() {
    local commit=$1
    shift
    if ! git cat-file -e "$commit^{commit}" 2>/dev/null; then
        echo "Missing commit $commit. Run git fetch origin, then retry." >&2
        exit 1
    fi
    git archive "$commit" -- "$@" | tar -xf - -C "$out"
}

extract_revision 0f6d8d20e867a73d6c19c710c1390b9c1d768805 prototypes/ast
frames=7266e88b5145e3db9e50b7da92baeecd0742f0e5
if [[ $scope == pr2 ]]; then
    # Reproduce PR #2 on its own, including its own snapshot of value.h.
    extract_revision "$frames" include/zyron src tests
else
    # Use one canonical ZyValue for frames, the scheduler and collections.
    extract_revision "$frames" include/zyron src tests ':!include/zyron/value.h'
    extract_revision 6367f173a516ce7a61bc91e13d6786efc5e1b7d3 include/zyron src/runtime tests/value
fi
ast="$out/prototypes/ast"
flags+=(-DZY_AST_WITH_MEMORY -I"$out/include" -Iinclude -Iprototypes/memory -I"$ast")
runtime=("$out/src/vm/frame.c" "$out/src/vm/suspend.c" "$out/src/runtime/closure.c")
compiler=("$ast/ast.c" "$out/src/compiler/symtable.c" "$out/src/compiler/semantic.c")

run_suite() {
    local name=$1
    shift
    printf '\n[%s]\n' "$name"
    "${CC:-gcc}" "${flags[@]}" src/memory/*.c "$@" -o "$out/$name.exe"
    "$out/$name.exe"
}

run_suite ast "$ast/ast.c" "$ast/test_ast.c"
# Link the full PR #2 implementation against Memory and AST for each test.
for name in symtable semantic frame closure functions suspend; do
    run_suite "$name" "${compiler[@]}" "${runtime[@]}" "$out/tests/test_$name.c"
done
if [[ $scope == pr2 ]]; then
    exit 0
fi

extract_revision ef43736cc157fc3cfb938fbded436dd648baa030 prototypes/async
extract_revision 98278d4f2680645c6307f67c8f10d767061081b2 prototypes/iteration prototypes/parser
extract_revision 62c858dbde9a7dd7dda5b16bb3a06ff76c8fe333 \
    include/collections src/collections tests/collections tests/support include/lexer src/lexer \
    include/zyron/source_span.h
async="$out/prototypes/async"
iteration="$out/prototypes/iteration"
parser="$out/prototypes/parser"
flags+=(-I"$async" -I"$iteration" -I"$parser")
values=("$out/src/runtime/"{conversion,number,operations,text,type,value}.c)
run_suite value "${values[@]}" "$out/tests/value/"*.c -lm
run_suite async "$async/async.c" "$async/test_async.c"
run_suite async-frame "${runtime[@]}" "$async/async.c" "$async/async_frame.c" \
    prototypes/memory/runtime_roots.c "${values[@]}" "$async/test_async_frame.c" -lm
run_suite iteration "$iteration/iterator.c" "$iteration/test_iterator.c"
run_suite generator "$iteration/generator.c" "$iteration/test_generator.c"
run_suite roots "${runtime[@]}" "$async/async.c" "$iteration/iterator.c" \
    prototypes/memory/runtime_roots.c tests/memory/tracker.c \
    tests/memory/integration/test_runtime_roots.c

run_suite generator-roots "${runtime[@]}" "$async/async.c" "$iteration/generator.c" \
    prototypes/memory/runtime_roots.c prototypes/memory/generator_roots.c \
    tests/memory/tracker.c tests/memory/integration/test_generator_roots.c "${values[@]}" -lm

# Count live allocations across the front end, native buffers and GC handles.
flags+=(-I"$out/tests" -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc
        -fno-builtin-free -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
run_suite semantic-memory "${compiler[@]}" "$out/src/lexer/lexer.c" \
    "$parser/pratt.c" "$parser/descent.c" "$out/tests/support/alloc.c" \
    tests/memory/integration/test_semantic_memory.c
collections=("$out/src/collections/"*.c "$out/tests/support/alloc.c")
run_suite collections "${collections[@]}" "$out/tests/collections/"*.c
run_suite collection-roots "${collections[@]}" "$async/async.c" "$iteration/iterator.c" \
    "$out/src/runtime/closure.c" \
    prototypes/memory/runtime_roots.c prototypes/memory/collection_roots.c \
    prototypes/memory/value_items.c "${values[@]}" tests/memory/integration/test_collection_roots.c -lm
