#!/bin/sh
# Wikipedia descriptions: which page is picked, built on its own.
#   tools/test-wiki.sh
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
${CXX:-c++} -std=c++17 -O1 -Wall -pthread -o "$out/t" tests/wiki_test.cpp src/wiki.cpp src/screenscraper.cpp src/net.cpp $(sdl2-config --cflags 2>/dev/null)
"$out/t"
