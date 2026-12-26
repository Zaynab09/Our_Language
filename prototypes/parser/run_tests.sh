#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
p=prototypes/parser
flags=(-std=c17 -Wall -Wextra -Werror -pedantic-errors -Iinclude -Iprototypes/ast "$@")
parser=(src/lexer/lexer.c prototypes/ast/ast.c "$p/pratt.c" "$p/descent.c")
"${CC:-cc}" "${flags[@]}" "${parser[@]}" "$p"/test_{pratt,descent}.c -o "$out/parser"
"$out/parser"
"${CC:-cc}" "${flags[@]}" -DZY_AST_WITH_MEMORY "${parser[@]}" src/memory/*.c \
    src/compiler/{semantic,symtable}.c src/runtime/{type,value,collection,number,text}.c \
    src/collections/*.c "$p/test_parser_semantics.c" -lm -o "$out/semantics"
"$out/semantics"
