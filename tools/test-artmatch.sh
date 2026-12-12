#!/bin/sh
# The box art finder's name matching, built on its own.
#   tools/test-artmatch.sh
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
${CXX:-c++} -std=c++17 -O1 -Wall -o "$out/t" tests/artmatch_test.cpp src/artmatch.cpp
"$out/t"
