#!/bin/sh
# Usage: print-bytes.sh <file descriptor> <count> [exit code]
head -c "$2" /dev/zero | tr '\0' 'x' >&"$1"
exit "${3:-0}"
