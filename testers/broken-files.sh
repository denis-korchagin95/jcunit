#!/bin/sh
# Usage: broken-files.sh <jcunit arguments>
# Runs jcunit in a directory with tests/good.test and the broken tests/unknown.test and tests/unterminated.test.
jcunit="$(pwd)/bin/jcunit"
dir=$(mktemp -d) || exit 1
trap 'rm -rf "${dir:?}"' EXIT
cd "$dir" || exit 1

print_test() {
    printf '@test("%s")\n@whenRun("/bin/echo")\n@expectOutput("stdout")\n\n\n' "$1"
}

mkdir tests
{ print_test "First test"; echo "@endtest"; print_test "Second test"; echo "@endtest"; } > tests/good.test
printf '@test("Unknown requirement")\n@given_file\n@whenRun("/bin/echo")\n@expectOutput("stdout")\n@endtest\n' > tests/unknown.test
{ print_test "Finished test"; printf '@endtest\n\n'; print_test "Unterminated test"; } > tests/unterminated.test

"$jcunit" --no-cache "$@"
