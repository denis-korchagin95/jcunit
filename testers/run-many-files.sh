#!/bin/sh
dir=$(mktemp -d) || exit 1
trap 'rm -rf "${dir:?}"' EXIT

i=0
while [ "$i" -lt "$1" ]; do
    printf '@test("test %s")\n@shouldBeSkipped\n@given("none")\n@whenRun("/bin/echo")\n@expectOutput("stdout")\n\n@endtest\n' "$i" > "$dir/$i.test"
    i=$((i + 1))
done

# the directory is passed twice to check that the repeated files are ignored
./bin/jcunit --no-cache "$dir" "$dir" | tail -n 1
