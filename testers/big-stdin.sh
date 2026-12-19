#!/bin/sh
# Usage: big-stdin.sh <program> <same|empty>
# The size is the max one: the content with its last newline takes 65535 bytes.
content=$(head -c 65534 /dev/zero | tr '\0' 'x')
[ "$2" = same ] && expected=$content || expected=

suite=$(mktemp) || exit 1
trap 'rm -f "$suite"' EXIT
i=0
while [ "$i" -lt 20 ]; do
    printf '@test("test %s")\n@given("stdin")\n%s\n@whenRun("%s")\n@expectOutput("stdout")\n%s\n@endtest\n' "$i" "$content" "$1" "$expected"
    i=$((i + 1))
done > "$suite"

./bin/jcunit --no-cache "$suite" | tail -n 1
