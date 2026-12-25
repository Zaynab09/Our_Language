#!/usr/bin/env bash
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
source prototypes/test_dependencies.sh
extract "$develop" include/lexer src/lexer include/zyron/source_span.h include/memory src/memory
extract "$classes" prototypes/ast/ast.{c,h}
extract "$functions" include/zyron/{semantic,symtable}.h src/compiler/{semantic,symtable}.c
p=prototypes/parser
flags=(-std=c17 -Wall -Wextra -Werror -pedantic-errors -I"$out/include" -I"$out/prototypes/ast" "$@")
parser=("$out/src/lexer/lexer.c" "$out/prototypes/ast/ast.c" "$p/pratt.c" "$p/descent.c")
"${CC:-cc}" "${flags[@]}" "${parser[@]}" "$p"/test_{pratt,descent}.c -o "$out/parser"
"$out/parser"
"${CC:-cc}" "${flags[@]}" -DZY_AST_WITH_MEMORY "${parser[@]}" "$out"/src/{compiler,memory}/*.c \
    "$p/test_parser_semantics.c" -o "$out/semantics"
"$out/semantics"
