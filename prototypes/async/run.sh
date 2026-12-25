#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT

frames=93ada065b89571b7548c47477d1bf0dbbceebc94
memory=f38d413d9650a7fbbc2792bac0dcc927c8b7c3cb
values=f38d413d9650a7fbbc2792bac0dcc927c8b7c3cb
ast=c54b8c01f87bb8334eab1f58971d206586b15966
collections=f38d413d9650a7fbbc2792bac0dcc927c8b7c3cb
iteration=98278d4f2680645c6307f67c8f10d767061081b2
extract() {
    git archive "$@" | tar -x -C "$out"
}
# Compile all modules against one version of value.h, including conversion support.
extract "$frames" include/zyron src/vm src/runtime src/compiler tests
extract "$memory" include/memory src/memory tests/memory prototypes/memory
extract "$values" include/zyron src/runtime tests/value
extract "$collections" include/collections src/collections
fault=606dceb468a122698ccaccd21542a060dfffdf96
extract "$fault" modules/metaclasses/include modules/metaclasses/src modules/metaclasses/tests/test_async_rescue.c
cc=${CC:-cc}
async=prototypes/async
flags=(-std=c17 -Wall -Wextra -Werror -pedantic -I"$out/include" -I"$async" -I"$out/prototypes/memory")
mem=("$out"/src/memory/*.c)
vm=("$out"/src/vm/*.c)
values_src=("$out"/src/runtime/{collection,conversion,number,operations,show,text,type,value}.c "$out"/src/collections/*.c)
roots="$out/prototypes/memory/runtime_roots.c"
build_test() {
    local name=$1
    shift
    echo "Testing $name"
    "$cc" "${flags[@]}" "$@" -lm -o "$out/$name.exe"
    "$out/$name.exe"
}

build_test async "$async/async.c" "$async/test_async.c"
integration=("$async/async.c" "$async/async_frame.c"
             "$roots" "${vm[@]}" "${mem[@]}" "${values_src[@]}")
build_test integration "$async/test_async_frame.c" "${integration[@]}"
fault_src=(-I"$out/modules/metaclasses/include" "$out"/modules/metaclasses/src/{diagnostic,value_diagnostic,fault}.c)
build_test async_fault "$async/test_async_fault.c" "${fault_src[@]}" "${integration[@]}"
test_rescue() {
    local scenario
    "$cc" "${flags[@]}" "$@" "${fault_src[@]}" "${integration[@]}" \
        "$out/modules/metaclasses/src/async_rescue.c" \
        "$out/modules/metaclasses/tests/test_async_rescue.c" -lm -o "$out/rescue.exe"
    for scenario in cancel_rescue error_identity invalid_wait cycle unhandled \
                    ensure_rethrow ensure_replace boundary_internal oom_depth; do
        "$out/rescue.exe" "async_$scenario"
    done
}
test_rescue
build_test stress "$async/test_stress.c" "${integration[@]}"
if [[ ${1:-} == --all ]]; then
    extract "$ast" prototypes/ast prototypes/classes include/zyron/source_span.h
    extract "$collections" include/lexer src/lexer
    extract "$iteration" prototypes/iteration
    sanitize=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie)
    ast_src=("$out"/prototypes/ast/{ast,test_ast}.c)
    classes_src=("$out"/prototypes/classes/{classes,test_classes}.c "${mem[@]}")
    shared_ast=(-DZY_AST_WITH_MEMORY -DZY_AST_WITH_LEXER "${ast_src[@]}" "$out/src/lexer/lexer.c" "${mem[@]}")
    build_test ast "${ast_src[@]}"
    build_test ast_shared "${shared_ast[@]}"
    build_test classes "${classes_src[@]}"
    build_test memory "${mem[@]}" "$out"/tests/memory/*.c
    build_test values "${values_src[@]}" "${mem[@]}" "$out"/tests/value/*.c


    "$cc" "${flags[@]}" -I"$out/prototypes/iteration" \
        -c "$out/tests/memory/integration/test_runtime_roots.c" -o "$out/roots.o"
    build_test roots "$out/prototypes/iteration/iterator.c" "$async/async.c" "$roots" \
        "$out/tests/memory/tracker.c" "$out/roots.o" "${vm[@]}" "${mem[@]}" "$out/src/runtime/closure.c"


    "$cc" "${flags[@]}" -I"$out/prototypes/ast" \
        -c "$out/src/compiler/semantic.c" -o "$out/semantic.o"
    for test in "$out"/tests/test_*.c; do
        build_test "$(basename "$test" .c)" -I"$out/prototypes/ast" "$test" \
            "${vm[@]}" "${mem[@]}" "$out/src/runtime/closure.c" "$out/src/compiler/symtable.c" \
            "$out/semantic.o" "$out/prototypes/ast/ast.c"
    done
    build_test sanitized "${sanitize[@]}" "$async/test_async_frame.c" "${integration[@]}"
    build_test sanitized_fault "${sanitize[@]}" "$async/test_async_fault.c" "${fault_src[@]}" "${integration[@]}"
    test_rescue "${sanitize[@]}"
    build_test sanitized_stress "${sanitize[@]}" "$async/test_stress.c" "${integration[@]}"
    build_test sanitized_ast "${sanitize[@]}" "${shared_ast[@]}"
    build_test sanitized_classes "${sanitize[@]}" "${classes_src[@]}"
fi
