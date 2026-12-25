#!/usr/bin/env bash
# Usage: bash tests/value/run.sh [release|undefined|sanitize]
# Until the memory and collection modules are in this branch, their sources are
# taken from MEMORY_REF (default origin/feature/memory-gc) and COLLECTIONS_REF
# (default origin/feature/collections).
set -euo pipefail

cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow)
case "${1:-release}" in
    release) flags+=(-O2 -DNDEBUG) ;;
    # Aborts on undefined behaviour, needs no sanitizer library.
    undefined) flags+=(-O1 -g -fsanitize=undefined -fsanitize-undefined-trap-on-error) ;;
    sanitize) flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all) ;;
    *) echo "Usage: bash tests/value/run.sh [release|undefined|sanitize]" >&2; exit 2 ;;
esac

deps=$out/deps
mkdir -p "$deps/include" "$deps/src"
# use_module <directory> <revision>
use_module() {
    if [ -d "src/$1" ]; then
        cp -r "include/$1" "$deps/include/"
        cp -r "src/$1" "$deps/src/"
    else
        git archive "$2" "include/$1" "src/$1" | tar -x -C "$deps"
    fi
}
use_module memory "${MEMORY_REF:-origin/feature/memory-gc}"
use_module collections "${COLLECTIONS_REF:-origin/feature/collections}"

"${CC:-gcc}" "${flags[@]}" -Iinclude -I"$deps/include" \
    src/runtime/{value,number,operations,text,type,conversion,collection,show}.c \
    "$deps"/src/{memory,collections}/*.c tests/value/*.c -lm -o "$out/value-tests.exe"
"$out/value-tests.exe"
