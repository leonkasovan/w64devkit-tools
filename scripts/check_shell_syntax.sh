#!/bin/sh
# Syntax-check every shell script, one file at a time.
#
# `sh -n a.sh b.sh` parses only a.sh and ignores the rest, so a per-file loop is
# required for the check to mean anything.
#
# Usage: check_shell_syntax.sh [shell]   (default: sh)
set -u

SHELL_BIN="${1:-sh}"
cd "$(dirname "$0")/.." || exit 1

failed=0
count=0
for f in scripts/*.sh tests/*.sh; do
    [ -f "$f" ] || continue
    count=$((count + 1))
    if ! "$SHELL_BIN" -n "$f"; then
        echo "syntax error: $f" >&2
        failed=$((failed + 1))
    fi
done

[ "$count" -gt 0 ] || { echo "error: no shell scripts found" >&2; exit 1; }
[ "$failed" -eq 0 ] || { echo "$failed file(s) failed syntax check" >&2; exit 1; }
echo "shell syntax: ok ($count files)"
