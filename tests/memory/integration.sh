#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."
out=$(mktemp -d)
out=$(cd "$out" && pwd)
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

# One isolated source tree for both the direct GCC tests and the team's CMake.
# Only select the files each branch owns. Never import a second copy of Memory.
extract_revision() {
    local commit=$1
    shift
    if ! git cat-file -e "$commit^{commit}" 2>/dev/null; then
        echo "Missing commit $commit. Run git fetch origin, then retry." >&2
        exit 1
    fi
    git archive "$commit" -- "$@" | tar -xf - -C "$out"
}

# The main suites use the sources merged into develop, including the
# Semantic await fix and Async cancellation tests. Never replace those
# sources with an older snapshot from another feature branch.
execution_ref=ef50a07cd014b18767d76d4eeda080ba5b4ed2d2
cmake_ref=bd55fe3ece9d2446bf6456aa2cbdae3a069a5772

mkdir -p "$out"/{include,src,tests,prototypes}
cp -R include/{memory,collections,lexer,zyron} "$out/include/"
cp -R src/{memory,collections,lexer,runtime,compiler,vm} "$out/src/"
cp -R tests/{memory,collections,lexer,value,support,integration} tests/test_*.c "$out/tests/"
cp -R prototypes/{memory,ast,classes,parser} "$out/prototypes/"
if [[ $scope == pr2 ]]; then
    # Only this explicit compatibility check uses the pre-annotation API.
    frame_ref=00be5b856bef2e7ac337643d2d535139e7dcfa9d
    extract_revision "$frame_ref" include/zyron/{closure,frame,semantic,suspend,symtable}.h \
        src/compiler/{semantic,symtable}.c src/runtime/closure.c src/vm/{frame,suspend}.c \
        tests/test_{closure,frame,functions,semantic,suspend,symtable,unwind}.c \
        tests/integration/test_parser_semantic.c
    flags+=(-DZY_MEMORY_PR2_COMPAT)
else
    cp -R prototypes/{iteration,async} "$out/prototypes/"
    extract_revision "$execution_ref" include/zyron/{bytecode.h,execution.h,opcodes.def} \
        src/bytecode src/cli src/compiler/{frontend.c,codegen.c,source_position.h} \
        src/vm/{vm.c,vm_internal.h,blueprint.c,iteration.c,tasks.c} \
        tests/execution examples/execution cmake/modules/execution.cmake
    cp -R modules "$out/"
fi
if [[ $mode == cmake ]]; then
    sanitize=OFF
    if [[ $scope == sanitize ]]; then sanitize=ON; fi
    extract_revision "$cmake_ref" CMakeLists.txt cmake tests/build prototypes/concurrency
    cmake -DSTRICT=ON -DSANITIZE="$sanitize" -P "$out/cmake/check.cmake"
    # The Async lifecycle cases are separate from the CTest rescue suite.
    for config in debug release; do
        echo "[async cancellation: $config]"
        bash "$out/prototypes/async/rescue_e2e/check-cancel.sh" "$out/build/check-$config/zyron"
        echo "Async cancellation checks passed ($config)"
    done
    exit 0
fi

cd "$out"
flags+=(-DZY_AST_WITH_MEMORY -Iinclude -Itests -Iprototypes/ast -Iprototypes/memory -Iprototypes/parser)
# Compile shared modules once. The --wrap tests need real allocator calls,
# including in optimized code. All objects and executables live in mktemp.
flags+=(-fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc -fno-builtin-free)
cc=${CC:-gcc}
run_suite() {
    local name=$1
    shift
    printf '\n[%s]\n' "$name"
    "$cc" "${flags[@]}" ./*.o "$@" -lm -o "$name.exe"
    "./$name.exe"
}

integration=tests/memory/integration
wrapped=(-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free tests/support/alloc.c)
"$cc" "${flags[@]}" -c src/memory/*.c prototypes/ast/ast.c src/compiler/{symtable,semantic}.c \
    src/lexer/lexer.c prototypes/parser/{pratt,descent}.c \
    src/vm/{frame,suspend}.c src/runtime/{closure,collection,conversion,number,operations,show,text,type,value}.c \
    src/collections/*.c
if [[ $scope != vm ]]; then
    run_suite ast prototypes/ast/test_ast.c
    for name in symtable semantic frame closure functions suspend unwind; do
        run_suite "$name" "tests/test_$name.c"
    done
    run_suite parser-semantics prototypes/parser/test_parser_semantics.c
    run_suite functions-parser tests/integration/test_parser_semantic.c
    run_suite semantic-memory "${wrapped[@]}" "$integration/test_semantic_memory.c"
    if [[ $scope == pr2 ]]; then exit 0; fi
fi

flags+=(-Iprototypes/async -Iprototypes/classes -Iprototypes/iteration
        -Isrc/runtime -Imodules/metaclasses/include)
"$cc" "${flags[@]}" -DZY_EXEC_GC_BUDGET=1 -c \
    src/bytecode/*.c src/compiler/{frontend,codegen}.c src/vm/{vm,blueprint,iteration,tasks}.c \
    src/runtime/{generator,iterator,iterator_value}.c prototypes/classes/classes.c \
    modules/metaclasses/src/*.c prototypes/async/{async,async_frame}.c prototypes/memory/*.c
run_suite vm-roots "${wrapped[@]}" "$integration/test_vm_roots.c"
if [[ $scope == vm ]]; then exit 0; fi
run_suite ast-lexer -DZY_AST_WITH_LEXER -DZY_AST_WITH_TYPES prototypes/ast/test_ast.c
run_suite classes -DZY_CLASSES_WITH_VALUE prototypes/classes/test_classes.c
run_suite value tests/value/*.c
run_suite async prototypes/async/test_async.c
run_suite async-frame prototypes/async/test_async_frame.c
run_suite async-fault prototypes/async/test_async_fault.c
run_suite async-stress prototypes/async/test_stress.c
run_suite iteration prototypes/iteration/test_iterator.c
run_suite iteration-values prototypes/iteration/test_iterator_value.c
run_suite generator prototypes/iteration/test_stream.c
run_suite roots tests/memory/tracker.c "$integration/test_runtime_roots.c"
run_suite generator-roots tests/memory/tracker.c "$integration/test_generator_roots.c"
run_suite collections "${wrapped[@]}" tests/collections/*.c
run_suite collection-roots "${wrapped[@]}" "$integration/test_collection_roots.c"
