#!/bin/sh
# Prints only the messages about the size of the output and the summary.
./bin/jcunit --no-cache "$1" | grep -E '^The .* MiB!$|^Passed: '
