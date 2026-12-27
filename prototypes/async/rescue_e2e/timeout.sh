# Bound each VM invocation even outside CTest. macOS ships Perl but not
# GNU timeout. A POSIX alarm survives exec and targets the interpreter.
zyron_run_limited() {
    local seconds=$1
    shift
    if command -v timeout >/dev/null; then
        timeout -k 2 "$seconds" "$@"
    elif command -v gtimeout >/dev/null; then
        gtimeout -k 2 "$seconds" "$@"
    elif command -v perl >/dev/null; then
        perl -e 'alarm shift; exec { $ARGV[0] } @ARGV or die "exec failed: $!\n"' "$seconds" "$@"
    else
        echo 'Install timeout, gtimeout or Perl to run the async tests.' >&2
        return 125
    fi
}
