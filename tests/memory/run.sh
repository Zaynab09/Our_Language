#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow)
case "${1:-release}" in
    release) flags+=(-O2 -DNDEBUG) ;;
    sanitize) flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
                       -fno-sanitize-recover=all) ;;
    audit) flags+=(-O0 -g -DZY_TEST_AUDIT -fno-builtin-malloc -fno-builtin-free
                    -Wl,--wrap=malloc,--wrap=free) ;;
    *) echo "Usage: bash tests/memory/run.sh [release|sanitize|audit]" >&2; exit 2 ;;
esac

"${CC:-gcc}" "${flags[@]}" -Iinclude src/memory/*.c tests/memory/*.c -o "$out/memory-tests.exe"
"$out/memory-tests.exe"
