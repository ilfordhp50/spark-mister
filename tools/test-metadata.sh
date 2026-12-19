#!/bin/sh
# Game details (gamelist.xml, libretro's tables, matching), built on its own.
#   tools/test-metadata.sh
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
${CXX:-c++} -std=c++17 -O1 -Wall -pthread -Ithird_party/stb $(sdl2-config --cflags) -o "$out/t" \
  tests/metadata_test.cpp src/metadata.cpp src/artmatch.cpp src/boxart.cpp src/artcompose.cpp src/screenscraper.cpp \
  src/library.cpp src/zip.cpp src/net.cpp $(sdl2-config --libs) 2>&1 | grep -v "^$" || true
"$out/t"
