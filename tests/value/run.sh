#!/usr/bin/env bash
# Usage: bash tests/value/run.sh [release|undefined|sanitize]
# Until the memory module is in this branch, its sources are taken from
# MEMORY_REF (default origin/feature/memory-gc).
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

memory=.
if [ ! -f src/memory/heap.c ]; then
    memory=$out/memory
    mkdir "$memory"
    git archive "${MEMORY_REF:-origin/feature/memory-gc}" include/memory src/memory |
        tar -x -C "$memory"
fi

"${CC:-gcc}" "${flags[@]}" -Iinclude -I"$memory/include" src/runtime/{value,number,operations,text,type,conversion}.c \
    "$memory"/src/memory/*.c tests/value/*.c -lm -o "$out/value-tests.exe"
"$out/value-tests.exe"
