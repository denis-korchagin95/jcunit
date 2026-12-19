#!/bin/sh
# Usage: terminate.sh <exit code|signal name> [stderr message]
echo ok
[ -z "$2" ] || echo "$2" >&2
case $1 in
    [0-9]*) exit "$1" ;;
    *) kill -s "$1" $$ ;;
esac
