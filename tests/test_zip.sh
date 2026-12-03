#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: zip
#desc: Test zip installation

PREFIX="${TEST_PREFIX:-C:/w64devkit}"
ZIP="$PREFIX/bin/zip.exe"
UNZIP="$PREFIX/bin/unzip.exe"

"$ZIP" -h >/dev/null

tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
echo "hello zip" > "$tmp/hello.txt"
echo "second file" > "$tmp/second.txt"

(
  cd "$tmp"
  "$ZIP" -q test.zip hello.txt second.txt
  test -s test.zip || { echo "error: zip produced no archive" >&2; exit 1; }

  if [ -x "$UNZIP" ]; then
    "$UNZIP" -t test.zip >/dev/null
    "$UNZIP" -q test.zip -d extracted
    diff -q hello.txt extracted/hello.txt
    diff -q second.txt extracted/second.txt
    echo "zip OK: archive created, verified, and extracted"
  else
    echo "zip OK: archive created (extraction check skipped: $UNZIP not found)"
  fi
)
