#!/bin/sh
set -eu
cd "$(git rev-parse --show-toplevel)"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lexer=bundle/feature/collections
ast=bundle/feature/classes
git archive -o "$tmp/lexer.tar" "$lexer" include/lexer include/zyron/source_span.h src/lexer
git archive -o "$tmp/ast.tar" "$ast" prototypes/ast/ast.c prototypes/ast/ast.h
tar -xf "$tmp/lexer.tar" -C "$tmp"
tar -xf "$tmp/ast.tar" -C "$tmp"
git show "${ast}:include/zyron/source_span.h" | cmp - "$tmp/include/zyron/source_span.h"
"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -pedantic-errors "$@" \
    -I"$tmp/include" -I"$tmp/prototypes/ast" \
    "$tmp/src/lexer/lexer.c" "$tmp/prototypes/ast/ast.c" \
    prototypes/parser/pratt.c prototypes/parser/descent.c \
    prototypes/parser/test_pratt.c prototypes/parser/test_descent.c -o "$tmp/test_parser"
"$tmp/test_parser"
