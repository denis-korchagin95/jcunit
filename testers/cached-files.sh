#!/bin/sh
# Prints how many test files the cache file has after different runs.
jcunit="$(pwd)/bin/jcunit"
dir=$(mktemp -d) || exit 1
trap 'rm -rf "${dir:?}"' EXIT
cd "$dir" || exit 1
unset JCUNIT_NO_CACHE

print_count() {
    echo "$1: $(LC_ALL=C tr '\0' '\n' < .jcunit_cache | LC_ALL=C grep -c 'suites/[0-9]*\.test$')"
}

mkdir suites
for i in $(seq 1100); do
    printf '@test("Test")\n@shouldBeSkipped\n@whenRun("/bin/echo")\n@expectOutput("stdout")\n@endtest\n' > "suites/$i.test"
done

"$jcunit" suites > /dev/null
print_count "all files"

"$jcunit" suites/1.test > /dev/null
print_count "after the run of one file"

rm suites/2.test
echo >> suites/3.test
"$jcunit" suites/3.test > /dev/null
print_count "after the removal of one file and the change of another"
