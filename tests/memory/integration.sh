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

# Build only the checked-out sources, with all products outside the tree.
if [[ $mode == cmake ]]; then
    sanitize=OFF
    if [[ $scope == sanitize ]]; then sanitize=ON; fi
    cmake -DSTRICT=ON -DSANITIZE="$sanitize" -DBUILD_ROOT="$out" -P cmake/check.cmake
    # The Async lifecycle cases are separate from the CTest rescue suite.
    for config in debug release; do
        echo "[async cancellation: $config]"
        bash prototypes/async/rescue_e2e/check-cancel.sh "$out/check-$config/zyron"
        echo "Async cancellation checks passed ($config)"
    done
    exit 0
fi

# Only the explicit pr2 compatibility check needs historical sources.
extract_revision() {
    local commit=$1
    shift
    if ! git cat-file -e "$commit^{commit}" 2>/dev/null; then
        echo "Missing commit $commit. Run git fetch origin, then retry." >&2
        exit 1
    fi
    git archive "$commit" -- "$@" | tar -xf - -C "$out"
}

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
    cp -R src/bytecode "$out/src/"
    cp -R modules "$out/"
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
    src/lexer/{lexer,literal}.c prototypes/parser/{pratt,descent}.c \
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
    src/bytecode/*.c src/compiler/{frontend,codegen}.c src/vm/{vm,blueprint,iteration,tasks,builtins,collections,modules}.c \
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
