#!/usr/bin/env bash
# Reproduce the CMake combination accepted in the concurrency branch.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
extract() {
    git archive "$@" | tar -x -C "$out"
}
extract a516b59929bceec325cdf9729b92ba1f60a08826 CMakeLists.txt cmake prototypes/concurrency tests/build
extract ab78838cb55167598fb65b54a6a3c41ca83d3707 include/memory src/memory tests/memory prototypes/memory
extract 93a8bc389a5cad37c3bba55c852de9fc183de2b7 include/zyron src/runtime tests/value
extract 72bc3e909c7bb6b5db5a8f8d5789469e57fecc6d include/collections include/lexer include/zyron/source_span.h src/collections src/lexer tests/collections tests/lexer tests/support
extract c54b8c01f87bb8334eab1f58971d206586b15966 prototypes/ast prototypes/classes
extract 93ada065b89571b7548c47477d1bf0dbbceebc94 include/zyron src/vm src/compiler src/runtime/closure.c tests
extract 98278d4f2680645c6307f67c8f10d767061081b2 prototypes/iteration prototypes/parser
extract ac8e1829e31df27595ca489f0eef8f2d8244506b modules/metaclasses/include modules/metaclasses/src
cp -R prototypes/async "$out/prototypes/"
echo 'zy_add_test(async.stress SOURCES prototypes/async/test_stress.c LINK zy_async_frame)' >> "$out/CMakeLists.txt"
cat >> "$out/CMakeLists.txt" <<'CMAKE'
zy_add_test(async.fault SOURCES prototypes/async/test_async_fault.c
    modules/metaclasses/src/diagnostic.c modules/metaclasses/src/value_diagnostic.c
    modules/metaclasses/src/fault.c INCLUDE modules/metaclasses/include LINK zy_async_frame)
CMAKE
cd "$out"
cmake -DSTRICT=ON -P cmake/check.cmake
