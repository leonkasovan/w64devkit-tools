#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: none
#desc: installed.ini lock under concurrent processes (production LockFileEx path)

ROOT=$(cd "$SOURCE_DIR/.." && pwd)
APP="$ROOT/w64devkit-tools.exe"
[ -x "$APP" ] || { echo "error: build $APP first (make)" >&2; exit 1; }

test_workdir state-lock
STATE="$TEST_WORK_DIR/installed.ini"
PREFIX_DIR="$TEST_WORK_DIR/prefix dir"

# Eight separate processes, each doing one production-path read-modify-replace
# of the same state file. Every record must survive; none may be lost.
names="zlib11 curl curl2 flac2 sdl2 sdl22 freetype freetype2"
for n in $names; do
    "$APP" "--record-installed=$STATE" "--prefix=$PREFIX_DIR" "--token=$n@1.0" &
done
wait

line=$(cat "$STATE")
case "$line" in
    *"="*) key=${line%%=*} ;;
    *) echo "error: malformed state file: $line" >&2; exit 1 ;;
esac
case "$key" in
    *"$PREFIX_DIR"*|*"prefix dir"*) ;;
    *) echo "error: unexpected key '$key'" >&2; exit 1 ;;
esac
case "$key" in
    *\\*) echo "error: key should use forward slashes: $key" >&2; exit 1 ;;
    *[A-Z]*) echo "error: key should be lower case: $key" >&2; exit 1 ;;
esac

missing=0
for n in $names; do
    case " ${line#*=} " in
        *" $n@1.0 "*) ;;
        *) echo "error: lost record $n" >&2; missing=$((missing + 1)) ;;
    esac
done
[ "$missing" -eq 0 ] || exit 1

count=$(printf '%s\n' "${line#*=}" | wc -w | tr -d ' ')
expected=$(printf '%s\n' $names | wc -l | tr -d ' ')
[ "$count" -eq "$expected" ] || {
    echo "error: expected $expected records, found $count: ${line#*=}" >&2; exit 1; }

# Idempotence: recording the same token again must not duplicate it.
"$APP" "--record-installed=$STATE" "--prefix=$PREFIX_DIR" "--token=zlib11@1.0"
count2=$(printf '%s\n' "$(cat "$STATE")" | sed 's/^[^=]*=//' | wc -w | tr -d ' ')
[ "$count2" -eq "$expected" ] || {
    echo "error: duplicate record after re-recording ($count2 entries)" >&2; exit 1; }

echo "OK: $expected records from $expected concurrent processes, key '$key'"
