#!/bin/sh
# Prints whether the cache file was written by the second run.
jcunit="$(pwd)/bin/jcunit"
fixtures="$(pwd)/tests/fixtures"
dir=$(mktemp -d) || exit 1
trap 'rm -rf "${dir:?}"' EXIT
cd "$dir" || exit 1
unset JCUNIT_NO_CACHE

run_again() {
    touch -t 202601010000 .jcunit_cache
    touch -t 202601010001 reference
    "$jcunit" "$2" > /dev/null
    if [ -n "$(find .jcunit_cache -newer reference)" ]; then
        echo "$1: written"
    else
        echo "$1: not written"
    fi
}

"$jcunit" "$fixtures/empty-stdin-inner.test" > /dev/null
run_again "the same file" "$fixtures/empty-stdin-inner.test"
run_again "another file" "$fixtures/reference-inner.test"
