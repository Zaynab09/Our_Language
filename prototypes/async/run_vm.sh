#!/usr/bin/env bash
# Run with bash prototypes/async/run_vm.sh from a full clone.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
extract() {
    git archive "$@" | tar -x -C "$out"
}
extract f38d413d9650a7fbbc2792bac0dcc927c8b7c3cb include src/memory src/runtime src/collections prototypes/memory
extract 9483c96fc2fc310856e68c30634587f05ceeae07 include/zyron/{frame,suspend,closure,symtable}.h src/vm/{frame,suspend}.c src/runtime/closure.c
extract af271c0eb39d2599ea2ba8b5667c3b057ef50ad9 include/zyron/{execution.h,bytecode.h,opcodes.def} src/vm/vm.c src/bytecode/{chunk,validator}.c
extract c54b8c01f87bb8334eab1f58971d206586b15966 prototypes/ast/ast.h
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -DZY_EXEC_GC_BUDGET=1 \
    -I"$out/include" -I"$out/prototypes/ast" -I"$out/prototypes/memory" -Iprototypes/async \
    "$out"/src/{runtime,collections,memory,vm}/*.c "$out"/src/bytecode/{chunk,validator}.c \
    "$out/prototypes/memory/runtime_roots.c" prototypes/async/{async,async_frame,test_async_vm}.c \
    -lm -o "$out/test_vm"
"$out/test_vm" "$out/output.bin"
