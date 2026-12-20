#!/bin/sh
file=$(mktemp) || exit 1
trap 'rm -f "$file"' EXIT
{
    seq 2000
    echo "---"
    seq 2000 | sed -e '2s/.*/X/' -e '1000d' -e '1999s/.*/Y/' -e '1999a\
Z'
} > "$file"

./bin/testers/diff-tester "$file"
