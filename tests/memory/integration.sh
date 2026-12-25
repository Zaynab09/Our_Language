#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow)
usage() {
    echo "Usage: bash tests/memory/integration.sh [release|sanitize] [all|pr2|vm]" >&2
    echo "       bash tests/memory/integration.sh cmake [sanitize]" >&2
    exit 2
}
mode=${1:-release}
scope=${2:-all}
[[ $# -le 2 ]] || usage
case "$mode" in
    release) flags+=(-O2) ;;
    sanitize) flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
                       -fno-sanitize-recover=all) ;;
    cmake) [[ $# == 1 || $scope == sanitize ]] || usage ;;
    *) usage ;;
esac
[[ $mode == cmake || $scope == all || $scope == pr2 || $scope == vm ]] || usage

# Use the current tree for Memory, Lexer, Collections and Value. Only extract
# files that are still pending in other branches, never their copies of Memory.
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
frame_ref=69b3a2e3e31f0601b0540805cb29a1b13f731a4a
async_ref=9bed0923f6c0488fd9a88b6e5f47b89b149495dd
iteration_ref=ffaf3c5c12b3bacf2581ce48ed25cb8722236f48
cmake_ref=a516b59929bceec325cdf9729b92ba1f60a08826
execution_ref=af271c0eb39d2599ea2ba8b5667c3b057ef50ad9
extract_revision "$ast_ref" prototypes/ast prototypes/classes
extract_revision "$frame_ref" include/zyron src tests
ast="$out/prototypes/ast"
flags+=(-DZY_AST_WITH_MEMORY -Iinclude -I"$out/include" -Iprototypes/memory -I"$ast")
runtime=("$out/src/vm/frame.c" "$out/src/vm/suspend.c" "$out/src/runtime/closure.c")
compiler=("$ast/ast.c" "$out/src/compiler/symtable.c" "$out/src/compiler/semantic.c")

run_suite() {
    local name=$1
    shift
    printf '\n[%s]\n' "$name"
    "${CC:-gcc}" "${flags[@]}" src/memory/*.c "$@" -o "$out/$name.exe"
    "$out/$name.exe"
}

if [[ $mode != cmake && $scope != vm ]]; then
    run_suite ast "$ast/ast.c" "$ast/test_ast.c"
    for name in symtable semantic frame closure functions suspend unwind; do
        run_suite "$name" "${compiler[@]}" "${runtime[@]}" "$out/tests/test_$name.c"
    done
    if [[ $scope == pr2 ]]; then exit 0; fi
fi

extract_revision "$iteration_ref" include/zyron src/runtime prototypes/iteration prototypes/parser
extract_revision "$execution_ref" include/zyron/{bytecode.h,execution.h,opcodes.def} \
    src/bytecode src/cli src/compiler/{frontend,codegen}.c src/vm/vm.c \
    tests/execution cmake/modules/execution.cmake

if [[ $mode == cmake || $scope != vm ]]; then
    extract_revision "$async_ref" prototypes/async
fi
if [[ $mode == cmake ]]; then
    sanitize=OFF
    if [[ $scope == sanitize ]]; then sanitize=ON; fi
    extract_revision "$cmake_ref" CMakeLists.txt cmake tests/build prototypes/concurrency
    for dir in include src tests; do
        cp -R "$dir/." "$out/$dir/"
    done
    cp -R prototypes/memory "$out/prototypes/"
    # Only the temporary tree gets the parser and target wiring for these pins.
    cp tests/memory/integration/parser.cmake "$out/cmake/modules/parser.cmake"
    sed -i 's@prototypes/iteration/iterator.c@prototypes/memory/value_items.c@' \
        "$out/cmake/modules/integration.cmake"
    sed -i 's@prototypes/iteration/iterator.c@src/runtime/iterator.c@
        /^zy_expect_module(execution)/c\include(tests/memory/integration/team.cmake)' "$out/CMakeLists.txt"
    cmake -DSTRICT=ON -DSANITIZE="$sanitize" -P "$out/cmake/check.cmake"
    exit 0
fi

async="$out/prototypes/async"
iteration="$out/prototypes/iteration"
parser="$out/prototypes/parser"
flags+=(-I"$async" -I"$iteration" -I"$parser" -I"$out/src/runtime" -Itests)
values=(src/runtime/{collection,conversion,number,operations,show,text,type,value}.c)
containers=(src/collections/*.c)
streams=("$out"/src/runtime/{generator,iterator,iterator_value}.c)
frontend=("${compiler[@]}" src/lexer/lexer.c "$parser/pratt.c" "$parser/descent.c")
wrapped=(-fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc -fno-builtin-free
         -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free tests/support/alloc.c)

# Collect between instructions as soon as one byte has been allocated.
run_suite vm-roots -DZY_EXEC_GC_BUDGET=1 "${wrapped[@]}" "${frontend[@]}" "${runtime[@]}" \
    "${values[@]}" "${containers[@]}" "$out"/src/bytecode/*.c "$out"/src/compiler/{frontend,codegen}.c \
    "$out/src/vm/vm.c" tests/memory/integration/test_vm_roots.c -lm
if [[ $scope == vm ]]; then exit 0; fi
run_suite semantic-memory "${wrapped[@]}" "${frontend[@]}" tests/memory/integration/test_semantic_memory.c
run_suite ast-lexer -DZY_AST_WITH_LEXER "$ast/ast.c" "$ast/test_ast.c" src/lexer/lexer.c
run_suite classes "$out/prototypes/classes/classes.c" "$out/prototypes/classes/test_classes.c"
run_suite value "${values[@]}" "${containers[@]}" tests/value/*.c -lm
run_suite async "$async/async.c" "$async/test_async.c"
common=("${runtime[@]}" "$async/async.c" prototypes/memory/runtime_roots.c "${values[@]}" "${containers[@]}")
run_suite async-frame "${common[@]}" "$async/async_frame.c" "$async/test_async_frame.c" -lm
run_suite async-stress "${common[@]}" "$async/async_frame.c" "$async/test_stress.c" -lm
run_suite iteration "${common[@]}" "${streams[@]}" "$iteration/test_iterator.c" -lm
run_suite generator "${common[@]}" "${streams[@]}" "$iteration/test_stream.c" -lm
run_suite roots "${common[@]}" "${streams[@]}" tests/memory/tracker.c tests/memory/integration/test_runtime_roots.c -lm
run_suite generator-roots "${common[@]}" "${streams[@]}" prototypes/memory/generator_roots.c \
    tests/memory/tracker.c tests/memory/integration/test_generator_roots.c -lm
run_suite collections "${wrapped[@]}" "${containers[@]}" tests/collections/*.c
run_suite collection-roots "${wrapped[@]}" "${common[@]}" "${streams[@]}" \
    prototypes/memory/{collection_roots,value_items}.c tests/memory/integration/test_collection_roots.c -lm
