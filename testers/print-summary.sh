#!/bin/sh
./bin/jcunit --no-cache "$1" | tail -n 1
