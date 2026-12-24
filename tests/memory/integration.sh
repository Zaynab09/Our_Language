#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow)
usage() {
    echo "Usage: bash tests/memory/integration.sh [release|sanitize] [all|pr2]" >&2
    echo "       bash tests/memory/integration.sh cmake [sanitize]" >&2
    exit 2
}
mode=${1:-release}
scope=${2:-all}
[[ $# -le 2 ]] || usage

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

ast_ref=c54b8c01f87bb8334eab1f58971d206586b15966
frame_ref=93ada065b89571b7548c47477d1bf0dbbceebc94
value_ref=93a8bc389a5cad37c3bba55c852de9fc183de2b7
collection_ref=72bc3e909c7bb6b5db5a8f8d5789469e57fecc6d
async_ref=5763e1f5d449b88879f736706030456d1100ae48
iteration_ref=ee579d6aab969e2adff4482c947ffe51fbebcb8b
# Older parser and borrowed-cursor fixtures still use the prototype API.
prototype_ref=98278d4f2680645c6307f67c8f10d767061081b2
cmake_ref=2d0cd725944d6bc7d5d24f99e74a4a0d81a9d1a0

extract_stream() {
    extract_revision "$iteration_ref" include/zyron/{generator,iterator,iter_status}.h \
        src/runtime/{generator.c,iterator.c,iterator_value.c,iterator_internal.h}
}

if [[ $mode == cmake ]]; then
    [[ $# == 1 || $2 == sanitize ]] || usage
    sanitize=OFF
    if [[ $scope == sanitize ]]; then sanitize=ON; fi
    # Run the team's pinned build with the current Memory and stream sources
    # so local changes are tested too. No branch checkout or merge is needed.
    extract_revision "$cmake_ref" CMakeLists.txt cmake tests/build
    extract_revision "$ast_ref" prototypes/ast prototypes/classes
    extract_revision "$frame_ref" include/zyron src tests
    extract_revision "$value_ref" include/zyron src/runtime tests/value
    extract_revision "$collection_ref" include src tests
    extract_revision "$async_ref" prototypes/async
    extract_revision "$prototype_ref" prototypes/iteration prototypes/parser
    for dir in include src prototypes tests; do
        cp -R "$dir/memory" "$out/$dir/"
    done
    extract_stream
    # The pinned CMake target lists the GC adapter but predates the stream runtime.
    cat >> "$out/CMakeLists.txt" <<'CMAKE'
target_sources(test_integration_generator_roots PRIVATE
    src/runtime/generator.c src/runtime/iterator.c src/runtime/iterator_value.c)
CMAKE
    cmake -DSTRICT=ON -DSANITIZE="$sanitize" -P "$out/cmake/check.cmake"
    exit 0
fi

[[ $scope == all || $scope == pr2 ]] || usage
case "$mode" in
    release) flags+=(-O2) ;;
    sanitize) flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
                       -fno-sanitize-recover=all) ;;
    *) usage ;;
esac

extract_revision "$ast_ref" prototypes/ast
extract_revision "$frame_ref" include/zyron src tests
extract_revision "$value_ref" include/zyron/value.h
extract_revision "$collection_ref" include/zyron/source_span.h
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
for name in symtable semantic frame closure functions suspend unwind; do
    run_suite "$name" "${compiler[@]}" "${runtime[@]}" "$out/tests/test_$name.c"
done
if [[ $scope == pr2 ]]; then
    exit 0
fi

extract_revision "$ast_ref" prototypes/classes
extract_revision "$value_ref" include/zyron src/runtime tests/value
extract_revision "$async_ref" prototypes/async
extract_revision "$prototype_ref" prototypes/iteration prototypes/parser
extract_revision "$collection_ref" \
    include/collections src/collections tests/collections tests/support include/lexer src/lexer
async="$out/prototypes/async"
iteration="$out/prototypes/iteration"
parser="$out/prototypes/parser"
flags+=(-I"$async" -I"$iteration" -I"$parser")
run_suite ast-lexer -DZY_AST_WITH_LEXER "$ast/ast.c" "$ast/test_ast.c" "$out/src/lexer/lexer.c"
run_suite classes "$out/prototypes/classes/classes.c" "$out/prototypes/classes/test_classes.c"
values=("$out/src/runtime/"{collection,conversion,number,operations,show,text,type,value}.c)
containers=("$out/src/collections/"*.c)
run_suite value "${values[@]}" "${containers[@]}" "$out/tests/value/"*.c -lm
run_suite async "$async/async.c" "$async/test_async.c"
run_suite async-frame "${runtime[@]}" "$async/async.c" "$async/async_frame.c" \
    prototypes/memory/runtime_roots.c "${values[@]}" "${containers[@]}" "$async/test_async_frame.c" -lm
run_suite iteration "$iteration/iterator.c" "$iteration/test_iterator.c"
run_suite generator "$iteration/generator.c" "$iteration/test_generator.c"
run_suite roots "${runtime[@]}" "$async/async.c" "$iteration/iterator.c" \
    prototypes/memory/runtime_roots.c tests/memory/tracker.c \
    tests/memory/integration/test_runtime_roots.c

extract_stream
run_suite generator-roots "${runtime[@]}" "$async/async.c" "$out"/src/runtime/{generator,iterator,iterator_value}.c \
    prototypes/memory/runtime_roots.c prototypes/memory/generator_roots.c \
    tests/memory/tracker.c tests/memory/integration/test_generator_roots.c "${values[@]}" "${containers[@]}" -lm

# Count live allocations across the front end, native buffers and GC handles.
flags+=(-I"$out/tests" -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc
        -fno-builtin-free -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
run_suite semantic-memory "${compiler[@]}" "$out/src/lexer/lexer.c" \
    "$parser/pratt.c" "$parser/descent.c" "$out/tests/support/alloc.c" \
    tests/memory/integration/test_semantic_memory.c
collections=("${containers[@]}" "$out/tests/support/alloc.c")
run_suite collections "${collections[@]}" "$out/tests/collections/"*.c
run_suite collection-roots "${collections[@]}" "$async/async.c" "$iteration/iterator.c" \
    "$out/src/runtime/closure.c" \
    prototypes/memory/runtime_roots.c prototypes/memory/collection_roots.c \
    prototypes/memory/value_items.c "${values[@]}" tests/memory/integration/test_collection_roots.c -lm
