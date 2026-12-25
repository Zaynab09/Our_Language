# Published revisions used by the Parser and Iterator integration tests.
develop=ea818a495cd775ab3d70eae1e1f246d4351a6271
classes=c54b8c01f87bb8334eab1f58971d206586b15966
value=a025641b323f95cdca3fba5da73979317a3ddc6c
functions=23e3e1a4dc5308ab7b6528128ecdd0be475cc206

# Full clones already contain these objects. Fetch a missing pin in shallow
# or single-branch clones without moving any local or remote-tracking branch.
extract() {
    local revision=$1
    shift
    if ! git cat-file -e "$revision^{commit}" 2>/dev/null; then
        git fetch --no-tags --no-write-fetch-head origin "$revision"
    fi
    git archive "$revision" -- "$@" | tar -xf - -C "$out"
}
