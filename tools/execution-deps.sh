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

extract iteration ee579d6aab969e2adff4482c947ffe51fbebcb8b prototypes/parser
extract classes c54b8c01f87bb8334eab1f58971d206586b15966 prototypes/ast
extract functions-closures 23e3e1a4dc5308ab7b6528128ecdd0be475cc206 include src tests/integration/test_parser_semantic.c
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
