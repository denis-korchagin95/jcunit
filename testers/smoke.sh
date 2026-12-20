#!/bin/sh
# Usage: smoke.sh [path to jcunit]
# The other tests are run by jcunit itself, so they can't notice that it treats any test as passed.
# The files have the .smoke extension, because some of them must fail and jcunit ./tests must skip them.
jcunit=${1:-./bin/jcunit}

check() {
    "$jcunit" --no-cache "tests/smoke/$1" > /dev/null 2>&1
    code=$?
    if [ "$code" -ne "$2" ]; then
        echo "$1: exit code $code, expected $2"
        exit 1
    fi
}

check pass.smoke 0
check wrong-output.smoke 2
check crash.smoke 2
check broken.smoke 2
check incomplete.smoke 2
echo "OK"
