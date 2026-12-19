#!/bin/sh
# It closes its outputs, so only waiting for its exit can hang.
echo started
echo "some error" >&2
exec >&- 2>&-
sleep 30
