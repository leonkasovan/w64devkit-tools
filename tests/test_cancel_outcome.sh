#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: none
#desc: Cancellation outcome reporting and interruption of a running script (offline)

ROOT=$(cd "$SOURCE_DIR/.." && pwd)
APP="$ROOT/w64devkit-tools.exe"
# The app always uses <prefix>/bin/sh.exe, so the prefix must be a real w64devkit.
W64DEVKIT="${TEST_PREFIX:-C:/w64devkit}"
W64DEVKIT="${W64DEVKIT%/}"

[ -x "$APP" ] || { echo "error: build $APP first (make)" >&2; exit 1; }
[ -f "$W64DEVKIT/bin/sh.exe" ] || {
    echo "error: $W64DEVKIT/bin/sh.exe not found; pass the w64devkit prefix" >&2; exit 1; }

test_workdir cancel
run_abs() { # <name> <absolute script> [extra]
    local name="$1" script="$2"
    shift 2
    "$APP" "--run-script=$script" "--log=$TEST_WORK_DIR/$name.log" \
           "--prefix=$W64DEVKIT" "$@"
}

run() { # <name> <script> [extra]
    local name="$1" script="$2"
    shift 2
    run_abs "$name" "$TEST_WORK_DIR/$script" "$@"
}

write() { printf '%s\n' "$2" > "$1"; chmod +x "$1"; }

# A run that completes before any cancellation lands must report success, not
# cancellation, even if a cancel request arrives afterwards.
write quick.sh '#!/bin/sh
echo fast
exit 0'
run quick quick.sh
grep -q 'RESULT: ok' "$TEST_WORK_DIR/quick.log" ||
    { echo "error: completed run not reported as ok" >&2; cat "$TEST_WORK_DIR/quick.log"; exit 1; }
echo "  ok: completed run reported as success"

# A cancelled run must not be reported as a build failure, and must not be
# reported as success either.
write hanging.sh '#!/bin/sh
exec sleep 60'
start=$(date +%s)
set +e
run hanging hanging.sh --cancel-after-ms=1200
status=$?
set -e
elapsed=$(( $(date +%s) - start ))
[ "$status" -eq 3 ] || { echo "error: expected status 3 for cancellation, got $status" >&2; exit 1; }
[ "$elapsed" -le 15 ] || { echo "error: cancellation slow (${elapsed}s)" >&2; exit 1; }
grep -q 'RESULT: cancelled' "$TEST_WORK_DIR/hanging.log" ||
    { echo "error: cancellation not reported" >&2; cat "$TEST_WORK_DIR/hanging.log"; exit 1; }
if grep -q 'RESULT: failed' "$TEST_WORK_DIR/hanging.log"; then
    echo "error: cancellation misreported as a failure" >&2; exit 1
fi
echo "  ok: cancellation reported, not as failure (${elapsed}s)"

# Cancellation racing the 800 ms launch window: the child must be killed, so a
# 60 s action cannot run to completion, and the run is reported as cancelled.
write nogate.sh '#!/bin/sh
touch body-ran.txt
exec sleep 60'
rm -f body-ran.txt
start=$(date +%s)
set +e
run_abs nogate "$TEST_WORK_DIR/nogate.sh" --cancel-after-ms=800
status=$?
set -e
elapsed=$(( $(date +%s) - start ))
rm -f body-ran.txt
[ "$elapsed" -le 10 ] || { echo "error: killed run outlived the cancel (${elapsed}s)" >&2; exit 1; }
[ "$status" -eq 3 ] || { echo "error: expected status 3, got $status" >&2; exit 1; }
grep -q 'RESULT: cancelled' "$TEST_WORK_DIR/nogate.log" ||
    { echo "error: cancellation not reported" >&2; exit 1; }
echo "  ok: cancel during a running script reported cancelled"

# Interruption check: the script signals that it started and then blocks; the
# cancel timer is short, so the second action must never happen.
write gated.sh '#!/bin/sh
touch gate-started.txt
sleep 30
touch gate-finished.txt'
rm -f gate-started.txt gate-finished.txt
set +e
run gated gated.sh --cancel-after-ms=1000
status=$?
set -e
[ "$status" -eq 3 ] || { echo "error: expected status 3, got $status" >&2; exit 1; }
[ -f gate-started.txt ] || { echo "error: script never started" >&2; exit 1; }
[ -f gate-finished.txt ] && { echo "error: cancelled script completed its work anyway" >&2; exit 1; }
echo "  ok: cancellation interrupted a started script before it could finish"

echo "OK"
