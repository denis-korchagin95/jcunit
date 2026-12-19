#!/bin/sh
# Usage: big-diff.sh <expected line> <actual line> <expected middle line> <actual middle line>
repeat() { yes "$1" | head -n 600; }

file=$(mktemp) || exit 1
trap 'rm -f "$file"' EXIT
{
    repeat "$1"; echo "$3"; repeat "$1"
    echo "---"
    repeat "$2"; echo "$4"; repeat "$2"
} > "$file"

./bin/testers/diff-tester "$file" | uniq -c | sed 's/^ *//'
