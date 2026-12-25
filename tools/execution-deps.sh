#!/bin/sh
# Temporary integration until these modules land in develop.
# Build from the exact Git objects tested together, without switching branches.
set -eu
mkdir -p build
stage=$(mktemp -d build/exec-deps.XXXXXXXX)
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/tree"

require_commit() {
    if ! git cat-file -e "$2^{commit}" 2>/dev/null; then
        echo "Missing $2. Fetch feature/$1 (full history) from the team repository." >&2
        exit 1
    fi
}

extract() {
    require_commit "$1" "$2"
    rev=$2
    shift 2
    git archive "$rev" -- "$@" > "$stage/source.tar"
    tar -xf "$stage/source.tar" -C "$stage/tree"
}

iteration=b3783f62f6172b9df27ab2817711115994d3fc9a
annotations=d158752be21935aac9ff13a30cbff812234e2382
extract iteration "$iteration" prototypes/parser \
    include/zyron/iter_status.h include/zyron/iterator.h include/zyron/generator.h \
    src/runtime/iterator.c src/runtime/iterator_value.c src/runtime/iterator_internal.h \
    src/runtime/generator.c

# PRs 12 and 13 share a base but neither contains the other. Merge only
# the two parser files changed by PR 13. A conflict leaves build/deps intact.
require_commit parser-annotations "$annotations"
base=$(git merge-base "$iteration" "$annotations")
for file in prototypes/parser/descent.c prototypes/parser/test_descent.c; do
    git show "$base:$file" > "$stage/base"
    git show "$annotations:$file" > "$stage/annotations"
    git merge-file "$stage/tree/$file" "$stage/base" "$stage/annotations"
done

extract classes 419270b8165aa47e981ca626fc277010ed858992 prototypes/ast prototypes/classes
# The semantic-types snapshot includes the closure and frame code from PR 2.
extract semantic-types 15cdcd58c200cb63c626254dae7061c8fd1b9245 include src \
    tests/integration/test_parser_semantic.c tests/test_semantic.c
extract async bfa3b235d8a5e42d3d2f30897db7c91ab2496de1 prototypes/async/async.c prototypes/async/async.h \
    prototypes/async/async_frame.c prototypes/async/async_frame.h

touch "$stage/tree/.ready"
if [ -d build/deps ]; then
    if [ ! -f build/deps/.ready ]; then
        echo "build/deps is not a generated directory" >&2
        exit 1
    fi
    mv build/deps "$stage/previous"
fi
mv "$stage/tree" build/deps
