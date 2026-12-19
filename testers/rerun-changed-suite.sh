#!/bin/sh
# Runs the same file twice with the cache enabled. Between the runs only the content changes:
# the path, the size and the modification time stay the same.
jcunit="$(pwd)/bin/jcunit"
dir=$(mktemp -d) || exit 1
trap 'rm -rf "${dir:?}"' EXIT
cd "$dir" || exit 1
unset JCUNIT_NO_CACHE

for name in "First test" "Other test"; do
    printf '@test("%s")\n@given("none")\n@whenRun("/bin/echo")\n@expectOutput("stdout")\n\n\n@endtest\n' "$name" > suite.test
    touch -t 202601010000 suite.test
    "$jcunit" --run-mode=detail --no-summary suite.test
done
