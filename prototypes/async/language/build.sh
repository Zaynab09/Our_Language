#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(git -C "$here" rev-parse --show-toplevel)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$root/build"
cd "$tmp"
mkdir -p include/{collections,lexer,memory,zyron} parser src/{bytecode,collections,lexer,memory,runtime,vm}
# Immutable snapshots, no checkout or merge into the working branch.
pins=(
c54b8c01f87bb8334eab1f58971d206586b15966
030e36f8ae9c89b2de34b9b58f60f6cba9f24a41
75c90083d0d028e1d645b3b913b10c75ad802a86
af271c0eb39d2599ea2ba8b5667c3b057ef50ad9
9483c96fc2fc310856e68c30634587f05ceeae07
a025641b323f95cdca3fba5da73979317a3ddc6c
ffaf3c5c12b3bacf2581ce48ed25cb8722236f48
)
for sha in "${pins[@]}"; do
    if ! git -C "$root" cat-file -e "$sha^{commit}" 2>/dev/null; then
        git -C "$root" fetch --no-tags https://github.com/Zaynab09/Our_Language.git "$sha"
    fi
done
source_file() {
    git -C "$root" show "${pins[$1]}:$2" > "$3"
}
source_file 0 prototypes/ast/ast.h include/ast.h
source_file 1 include/collections/common.h include/collections/common.h
source_file 1 include/collections/sequence.h include/collections/sequence.h
source_file 1 include/collections/span.h include/collections/span.h
source_file 1 include/collections/table.h include/collections/table.h
source_file 1 include/lexer/lexer.h include/lexer/lexer.h
source_file 2 include/memory/allocator.h include/memory/allocator.h
source_file 2 include/memory/arena.h include/memory/arena.h
source_file 2 include/memory/gc.h include/memory/gc.h
source_file 2 include/memory/heap.h include/memory/heap.h
source_file 3 include/zyron/bytecode.h include/zyron/bytecode.h
source_file 4 include/zyron/closure.h include/zyron/closure.h
source_file 5 include/zyron/collection.h include/zyron/collection.h
source_file 5 include/zyron/conversion.h include/zyron/conversion.h
source_file 3 include/zyron/execution.h include/zyron/execution.h
source_file 4 include/zyron/frame.h include/zyron/frame.h
source_file 3 include/zyron/opcodes.def include/zyron/opcodes.def
source_file 5 include/zyron/operations.h include/zyron/operations.h
source_file 4 include/zyron/semantic.h include/zyron/semantic.h
source_file 1 include/zyron/source_span.h include/zyron/source_span.h
source_file 4 include/zyron/suspend.h include/zyron/suspend.h
source_file 4 include/zyron/symtable.h include/zyron/symtable.h
source_file 5 include/zyron/text.h include/zyron/text.h
source_file 5 include/zyron/type.h include/zyron/type.h
source_file 5 include/zyron/value.h include/zyron/value.h
source_file 0 prototypes/ast/ast.c parser/ast.c
source_file 3 src/compiler/codegen.c parser/codegen.c
source_file 6 prototypes/parser/descent.c parser/descent.c
source_file 6 prototypes/parser/descent.h parser/descent.h
source_file 3 src/compiler/frontend.c parser/frontend.c
source_file 3 src/cli/loader.c parser/loader.c
source_file 3 src/cli/loader.h parser/loader.h
source_file 3 src/cli/main.c parser/main.c
source_file 6 prototypes/parser/parser_internal.h parser/parser_internal.h
source_file 6 prototypes/parser/pratt.c parser/pratt.c
source_file 6 prototypes/parser/pratt.h parser/pratt.h
source_file 4 src/compiler/semantic.c parser/semantic.c
source_file 4 src/compiler/symtable.c parser/symtable.c
source_file 3 src/bytecode/chunk.c src/bytecode/chunk.c
source_file 3 src/bytecode/disasm.c src/bytecode/disasm.c
source_file 3 src/bytecode/file.c src/bytecode/file.c
source_file 3 src/bytecode/validator.c src/bytecode/validator.c
source_file 1 src/collections/internal.h src/collections/internal.h
source_file 1 src/collections/sequence.c src/collections/sequence.c
source_file 1 src/collections/span.c src/collections/span.c
source_file 1 src/collections/table.c src/collections/table.c
source_file 1 src/lexer/lexer.c src/lexer/lexer.c
source_file 2 src/memory/allocator.c src/memory/allocator.c
source_file 2 src/memory/arena.c src/memory/arena.c
source_file 2 src/memory/gc.c src/memory/gc.c
source_file 2 src/memory/heap.c src/memory/heap.c
source_file 2 src/memory/internal.h src/memory/internal.h
source_file 4 src/runtime/closure.c src/runtime/closure.c
source_file 5 src/runtime/collection.c src/runtime/collection.c
source_file 5 src/runtime/conversion.c src/runtime/conversion.c
source_file 5 src/runtime/nesting.h src/runtime/nesting.h
source_file 5 src/runtime/number.c src/runtime/number.c
source_file 5 src/runtime/number.h src/runtime/number.h
source_file 5 src/runtime/operations.c src/runtime/operations.c
source_file 5 src/runtime/show.c src/runtime/show.c
source_file 5 src/runtime/text.c src/runtime/text.c
source_file 5 src/runtime/type.c src/runtime/type.c
source_file 5 src/runtime/value.c src/runtime/value.c
source_file 4 src/vm/frame.c src/vm/frame.c
source_file 4 src/vm/suspend.c src/vm/suspend.c
source_file 3 src/vm/vm.c src/vm/vm.c
git -c core.autocrlf=false apply --whitespace=nowarn "$here/language.patch"
flags=(-std=c17 -DZY_AST_WITH_MEMORY -Iparser -Iinclude -I"$here/.." -Wall -Wextra -Werror)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-g -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie -DZY_EXEC_GC_BUDGET=1)
fi
output="$root/build/zyron-async"
case "$("${CC:-cc}" -dumpmachine)" in
    *mingw*) output+=.exe; flags+=(-static) ;;
esac
"${CC:-cc}" "${flags[@]}" parser/*.c src/{bytecode,runtime,memory,collections,lexer,vm}/*.c \
    "$here/../async.c" -lm -o "$output"
