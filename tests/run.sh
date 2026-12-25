#!/usr/bin/env bash
# Usage: bash tests/run.sh [lexer|collections|all] [release|sanitize|all]
# Suites and modes are independent and run at the same time.
set -euo pipefail

cd "$(dirname "$0")/.."
suites=(lexer collections)
modes=(release sanitize)
[[ "${1:-all}" == all ]] || suites=("$1")
[[ "${2:-all}" == all ]] || modes=("$2")
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT

run() {
    local suite=$1 mode=$2
    local flags=(-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow
                 -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc -fno-builtin-free
                 -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
    case "$mode" in
        release) flags+=(-O2 -DNDEBUG) ;;
        sanitize) flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
                          -fno-sanitize-recover=all) ;;
        *) echo "Unknown mode: $mode" >&2; return 2 ;;
    esac
    "${CC:-gcc}" "${flags[@]}" -Iinclude -Itests "src/$suite"/*.c "tests/$suite"/*.c \
        tests/support/alloc.c -o "$out/$suite-$mode"
    timeout 60 "$out/$suite-$mode"
}

names=() pids=()
for suite in "${suites[@]}"; do
    for mode in "${modes[@]}"; do
        run "$suite" "$mode" >"$out/$suite-$mode.log" 2>&1 &
        pids+=("$!"); names+=("$suite-$mode")
    done
done
failed=0
for i in "${!pids[@]}"; do
    if wait "${pids[$i]}"; then result=PASS; else result=FAIL; failed=1; fi
    echo "== ${names[$i]}: $result"
    cat "$out/${names[$i]}.log"
done
exit "$failed"
