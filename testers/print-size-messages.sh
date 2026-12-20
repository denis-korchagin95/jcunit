#!/bin/sh
./bin/jcunit --no-cache "$1" | grep -E '^The .* MiB!$|^Passed: '
