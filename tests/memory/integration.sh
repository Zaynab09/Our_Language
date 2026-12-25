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

ast_ref=419270b8165aa47e981ca626fc277010ed858992
frame_ref=f932b4adc2afd04b1708c5fd728ca3728c697c90
types_ref=15cdcd58c200cb63c626254dae7061c8fd1b9245
parser_ref=d158752be21935aac9ff13a30cbff812234e2382
async_ref=bfa3b235d8a5e42d3d2f30897db7c91ab2496de1
value_ref=ccb5e6bde4dfa8a9ee8bbe23a12af47b6bb4bb7b
execution_ref=19470c569ae293a7b05bd5e0816b45a1264f04a9
cmake_ref=bd55fe3ece9d2446bf6456aa2cbdae3a069a5772

mkdir -p "$out"/{include,src,tests,prototypes}
cp -R include/{memory,collections,lexer,zyron} "$out/include/"
cp -R src/{memory,collections,lexer,runtime} "$out/src/"
cp -R tests/{memory,collections,lexer,value,support} "$out/tests/"
cp -R prototypes/memory "$out/prototypes/"
extract_revision "$ast_ref" prototypes/ast prototypes/classes
# Keep the focused PR #2 check independent of the optional type checker (PR #10).
if [[ $scope == pr2 ]]; then
    extract_revision "$frame_ref" include/zyron src tests
else
    extract_revision "$types_ref" include/zyron src tests
    extract_revision "$value_ref" include/zyron/type.h src/runtime/show.c \
        tests/value/test_collection.c tests/value/test_type.c
    extract_revision "$parser_ref" include/zyron src/runtime prototypes/iteration prototypes/parser
    extract_revision "$async_ref" prototypes/async
    extract_revision "$execution_ref" include/zyron/{bytecode.h,execution.h,opcodes.def} \
        src/bytecode src/cli src/compiler/{frontend,codegen}.c src/vm/{vm.c,vm_internal.h,blueprint.c,iteration.c,tasks.c} \
        tests/execution examples/execution cmake/modules/execution.cmake
    cp -R modules "$out/"
    # PR #13 does not yet parse async/await. Use only the two parser hunks
    # from PR #6. The current AST and semantic analyzer already support them.
    echo "Staging PR #6 async/await parser support in the temporary tree"
    git show "$execution_ref:tools/execution-async.patch" |
        (cd "$out" && git apply --include='prototypes/parser/*.c' -)
    # Keep the public tests buildable against the unextended PR #2/#12 APIs.
    features=(-DZY_MEMORY_TEST_ANNOTATIONS -DZY_MEMORY_TEST_ASYNC)
fi
if [[ $mode == cmake ]]; then
    sanitize=OFF
    if [[ $scope == sanitize ]]; then sanitize=ON; fi
    extract_revision "$cmake_ref" CMakeLists.txt cmake tests/build prototypes/concurrency
    # PR #13's parser.syntax uses its own malloc-backed test arena. Remove
    # this one-line cleanup once blueprint_meta resets it on the parser branch.
    echo "Resetting the mock arena in the temporary parser.syntax test (PR #13)"
    (cd "$out" && git apply tests/memory/integration/parser-arena.patch)
    CFLAGS="${CFLAGS:-} ${features[*]}" cmake -DSTRICT=ON -DSANITIZE="$sanitize" -P "$out/cmake/check.cmake"
    exit 0
fi

cd "$out"
flags+=(-DZY_AST_WITH_MEMORY -Iinclude -Itests -Iprototypes/ast -Iprototypes/memory)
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

"$cc" "${flags[@]}" -c src/memory/*.c prototypes/ast/ast.c src/compiler/{symtable,semantic}.c \
    src/vm/{frame,suspend}.c src/runtime/{closure,collection,conversion,number,operations,show,text,type,value}.c \
    src/collections/*.c
if [[ $scope != vm ]]; then
    run_suite ast prototypes/ast/test_ast.c
    for name in symtable semantic frame closure functions suspend unwind; do
        run_suite "$name" "tests/test_$name.c"
    done
    if [[ $scope == pr2 ]]; then exit 0; fi
fi

flags+=(-Iprototypes/async -Iprototypes/classes -Iprototypes/iteration -Iprototypes/parser
        -Isrc/runtime -Imodules/metaclasses/include)
integration=tests/memory/integration
wrapped=(-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free tests/support/alloc.c)
"$cc" "${flags[@]}" -DZY_EXEC_GC_BUDGET=1 -c src/lexer/lexer.c prototypes/parser/{pratt,descent}.c \
    src/bytecode/*.c src/compiler/{frontend,codegen}.c src/vm/{vm,blueprint,iteration,tasks}.c \
    src/runtime/{generator,iterator,iterator_value}.c prototypes/classes/classes.c \
    modules/metaclasses/src/*.c prototypes/async/{async,async_frame}.c prototypes/memory/*.c
run_suite vm-roots "${features[@]}" "${wrapped[@]}" "$integration/test_vm_roots.c"
if [[ $scope == vm ]]; then exit 0; fi
run_suite semantic-memory "${features[@]}" "${wrapped[@]}" "$integration/test_semantic_memory.c"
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
