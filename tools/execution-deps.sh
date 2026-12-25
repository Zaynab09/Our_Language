#!/bin/sh
# Temporary integration until these modules land in develop.
# Build from the exact Git objects tested together, without switching branches.
set -eu
mkdir -p build
stage=$(mktemp -d build/exec-deps.XXXXXXXX)
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/tree"

extract() {
    branch=$1
    rev=$2
    shift 2
    if ! git cat-file -e "$rev^{commit}" 2>/dev/null; then
        echo "Missing $rev. Fetch feature/$branch (full history) from the team repository." >&2
        exit 1
    fi
    git archive "$rev" -- "$@" > "$stage/source.tar"
    tar -xf "$stage/source.tar" -C "$stage/tree"
}

extract iteration c6c5b0183452470ce3664626bcf360d76378ae88 prototypes/parser \
    include/zyron/iter_status.h include/zyron/iterator.h include/zyron/generator.h \
    src/runtime/iterator.c src/runtime/iterator_value.c src/runtime/iterator_internal.h \
    src/runtime/generator.c
extract classes 9416ed0c8039b3286377d530bd9994f1d732f177 prototypes/ast prototypes/classes
extract functions-closures 987f75ce86a6ebcba6bea8f5940f7fd528c15776 include src tests/integration/test_parser_semantic.c
# Match the async prototype's function flag, prefix await and cancel builtin.
# Apply only the temporary frontend bridge, never its experimental VM/ISA.
git apply --directory="$stage/tree" tools/execution-async.patch
extract metaclasses 606dceb468a122698ccaccd21542a060dfffdf96 modules/metaclasses/include modules/metaclasses/src
extract async 7f1133b95b70651e6bb025e0e2f5818ad83e5777 prototypes/async/async.c prototypes/async/async.h \
    prototypes/async/async_frame.c prototypes/async/async_frame.h
# Value landed in develop at a025641b323f95cdca3fba5da73979317a3ddc6c.
# Build it from src/runtime so the VM always uses the matching local headers.

touch "$stage/tree/.ready"
if [ -d build/deps ]; then
    if [ ! -f build/deps/.ready ]; then
        echo "build/deps is not a generated directory" >&2
        exit 1
    fi
    mv build/deps "$stage/previous"
fi
mv "$stage/tree" build/deps
