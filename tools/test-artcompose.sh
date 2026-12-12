#!/bin/sh
# Composed box art (box + flag + cartridge or disc), built on its own.
#   tools/test-artcompose.sh [folder to write the pictures to]
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
${CXX:-c++} -std=c++17 -O1 -Wall -o "$out/t" tests/artcompose_test.cpp src/artcompose.cpp src/artmatch.cpp
"$out/t" "$@"
