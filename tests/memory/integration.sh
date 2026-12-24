#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow)
case "${1:-release}" in
    release) flags+=(-O2) ;;
    sanitize) flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
                       -fno-sanitize-recover=all) ;;
    *) echo "Usage: bash tests/memory/integration.sh [release|sanitize]" >&2; exit 2 ;;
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
extract_revision b91a0952993f917bf01fa0b0a4f57bd2076085de include/zyron src tests
extract_revision c79b466713b17f769883aec96280f54346503ea4 prototypes/async
extract_revision 425d074aef10ec0d55be91223ee693e93566773e prototypes/iteration
extract_revision a9746b7d20b54a2193853ca5f0fb0fe976c04fb8 \
    include/collections src/collections tests/collections tests/support

ast="$out/prototypes/ast"
async="$out/prototypes/async"
iteration="$out/prototypes/iteration"
flags+=(-DZY_AST_WITH_MEMORY -Iinclude -Iprototypes/memory -I"$out/include"
        -I"$ast" -I"$async" -I"$iteration")
runtime=("$out/src/vm/frame.c" "$out/src/vm/suspend.c" "$out/src/runtime/closure.c")

run_suite() {
    local name=$1
    shift
    printf '\n[%s]\n' "$name"
    "${CC:-gcc}" "${flags[@]}" src/memory/*.c "$@" -o "$out/$name.exe"
    "$out/$name.exe"
}

run_suite ast "$ast/ast.c" "$ast/test_ast.c"
run_suite semantic "$ast/ast.c" "$out/src/compiler/symtable.c" \
    "$out/src/compiler/semantic.c" "$out/tests/test_semantic.c"
for name in closure functions suspend; do
    run_suite "$name" "${runtime[@]}" "$out/src/compiler/symtable.c" "$out/tests/test_$name.c"
done
run_suite async "$async/async.c" "$async/test_async.c"
run_suite iteration "$iteration/iterator.c" "$iteration/test_iterator.c"
run_suite roots "${runtime[@]}" "$async/async.c" "$iteration/iterator.c" \
    prototypes/memory/runtime_roots.c tests/memory/tracker.c \
    tests/memory/integration/test_runtime_roots.c

# Firuz's allocation tracker covers both the native buffers and GC handles.
flags+=(-I"$out/tests" -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc
        -fno-builtin-free -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
collections=("$out/src/collections/"*.c "$out/tests/support/alloc.c")
run_suite collections "${collections[@]}" "$out/tests/collections/"*.c
run_suite collection-roots "${collections[@]}" "$async/async.c" "$iteration/iterator.c" \
    "$out/src/runtime/closure.c" \
    prototypes/memory/runtime_roots.c prototypes/memory/collection_roots.c \
    tests/memory/integration/test_collection_roots.c
