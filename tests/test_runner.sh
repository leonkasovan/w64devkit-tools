#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: none
#desc: Process runner: exit codes, streaming, spaces, cleanup, cancellation (offline)

ROOT=$(cd "$SOURCE_DIR/.." && pwd)
APP="$ROOT/w64devkit-tools.exe"
# The prefix must be a real w64devkit folder: the app always uses <prefix>/bin/sh.exe.
W64DEVKIT="${TEST_PREFIX:-C:/w64devkit}"
W64DEVKIT="${W64DEVKIT%/}"

[ -x "$APP" ] || { echo "error: build $APP first (make)" >&2; exit 1; }
[ -f "$W64DEVKIT/bin/sh.exe" ] || {
    echo "error: $W64DEVKIT/bin/sh.exe not found; pass the w64devkit prefix" >&2; exit 1; }

test_workdir runner
mkdir -p "helper dir" "prefix dir"
MARKER="$TEST_WORK_DIR/marker.txt"

run() { # <logname> <script> [extra args]
    local name="$1" script="$2"
    shift 2
    "$APP" "--run-script=$script" "--log=$TEST_WORK_DIR/$name.log" \
           "--prefix=$W64DEVKIT" "$@"
}

write() { printf '%s\n' "$2" > "helper dir/$1"; chmod +x "helper dir/$1"; }

# 1. Success, with spaces in the script path, and the prefix forwarded intact.
write ok.sh '#!/bin/sh
echo "cwd=$(pwd)"
echo "prefix=$1"
exit 0'
rm -f "$MARKER"
run ok "helper dir/ok.sh"
grep -q 'RESULT: ok' "$TEST_WORK_DIR/ok.log"
grep -q "prefix=$W64DEVKIT" "$TEST_WORK_DIR/ok.log" ||
    { echo "error: prefix argument not forwarded intact" >&2; cat "$TEST_WORK_DIR/ok.log"; exit 1; }
grep -q 'cwd=.*/helper dir' "$TEST_WORK_DIR/ok.log" ||
    { echo "error: script did not run from its own directory" >&2; cat "$TEST_WORK_DIR/ok.log"; exit 1; }
echo "  ok: success path with spaces preserved"

# 1b. A folder without bin/sh.exe is rejected before any script runs.
write never.sh '#!/bin/sh
echo "should not run"
exit 0'
mkdir -p "not-a-w64devkit"
set +e
"$APP" "--run-script=$TEST_WORK_DIR/helper dir/never.sh" "--log=$TEST_WORK_DIR/noprefix.log" \
       "--prefix=$TEST_WORK_DIR/not-a-w64devkit"
status=$?
set -e
[ "$status" -eq 2 ] || { echo "error: expected status 2 for a non-w64devkit prefix, got $status" >&2; exit 1; }
grep -q 'bin.sh.exe is missing' "$TEST_WORK_DIR/noprefix.log" ||
    { echo "error: missing sh.exe not explained" >&2; cat "$TEST_WORK_DIR/noprefix.log"; exit 1; }
if grep -q 'should not run' "$TEST_WORK_DIR/noprefix.log"; then
    echo "error: script ran despite an invalid prefix" >&2; exit 1
fi
echo "  ok: prefix without sh.exe rejected"

# 2. Child exit code is propagated as a failure.
write exit7.sh '#!/bin/sh
echo "about to fail"
exit 7'
set +e
run exit7 "helper dir/exit7.sh"
status=$?
set -e
[ "$status" -eq 1 ] || { echo "error: expected exit status 1, got $status" >&2; exit 1; }
grep -q 'RESULT: failed (exit code 7)' "$TEST_WORK_DIR/exit7.log" ||
    { echo "error: exit code 7 not reported" >&2; cat "$TEST_WORK_DIR/exit7.log"; exit 1; }
echo "  ok: nonzero child exit code reported"

# 3. Large output is streamed, not truncated or reordered.
write flood.sh '#!/bin/sh
i=0
while [ $i -lt 3000 ]; do echo "line $i"; i=$((i + 1)); done'
run flood "helper dir/flood.sh"
lines=$(grep -c '^line ' "$TEST_WORK_DIR/flood.log")
[ "$lines" -eq 3000 ] || { echo "error: streamed $lines of 3000 lines" >&2; exit 1; }
echo "  ok: 3000 lines streamed"

# 4. A foreground descendant is killed when the job is cancelled, promptly.
write fg.sh '#!/bin/sh
echo "starting foreground tree"
/bin/sh -c "echo grandchild-running; sleep 30"'
start=$(date +%s)
set +e
run fg "helper dir/fg.sh" --cancel-after-ms=1500
status=$?
set -e
elapsed=$(( $(date +%s) - start ))
[ "$status" -eq 3 ] || { echo "error: expected cancellation status 3, got $status" >&2; exit 1; }
[ "$elapsed" -le 20 ] || { echo "error: cancellation took ${elapsed}s" >&2; exit 1; }
grep -q 'RESULT: cancelled' "$TEST_WORK_DIR/fg.log"
grep -q 'job: 0 process(es) still running at end' "$TEST_WORK_DIR/fg.log" ||
    { echo "error: descendant survived cancellation" >&2; cat "$TEST_WORK_DIR/fg.log"; exit 1; }
echo "  ok: cancellation killed the foreground tree in ${elapsed}s"

echo "OK"
