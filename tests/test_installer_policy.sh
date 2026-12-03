#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: none
#desc: Installer supply-chain policy (HTTPS, pinned digests, no plain http)

ROOT=$(cd "$SOURCE_DIR/.." && pwd)
MANIFEST="$ROOT/scripts/checksums.sha256"

[ -f "$MANIFEST" ] || { echo "error: $MANIFEST is missing" >&2; exit 1; }

# 1. No plain-http downloads anywhere in the installer layer.
if grep -rn 'http://' "$ROOT/scripts"/install_*.sh "$ROOT/scripts/common.sh" >/dev/null 2>&1; then
    echo "error: plain-http URL found in the installer layer" >&2
    grep -rn 'http://' "$ROOT/scripts"/install_*.sh "$ROOT/scripts/common.sh" >&2
    exit 1
fi

# 2. Manifest syntax: "<64 hex chars>  <name>".
if grep -v '^#' "$MANIFEST" | grep -v '^$' | grep -vE '^[0-9a-f]{64}  [^ ]+$' >/dev/null; then
    echo "error: malformed entry in scripts/checksums.sha256" >&2
    grep -v '^#' "$MANIFEST" | grep -v '^$' | grep -vE '^[0-9a-f]{64}  [^ ]+$' >&2
    exit 1
fi

# 3. Every literal artifact name passed to fetch_verified must be pinned.
missing=0
while read -r name; do
    [ -n "$name" ] || continue
    case "$name" in
        *'$'*)
            # Expanded at run time; fetch_verified() fails closed when the
            # resulting name has no entry, so it cannot download unverified.
            echo "note: dynamic artifact name checked at run time: $name"
            continue
            ;;
    esac
    if ! grep -qE "^[0-9a-f]{64}  ${name}$" "$MANIFEST"; then
        echo "error: no pinned digest for '$name'" >&2
        missing=$((missing + 1))
    fi
done < <(grep -hoE 'fetch_verified "[^"]+"' "$ROOT/scripts"/install_*.sh |
         sed -E 's/^fetch_verified "//; s/"$//' | sort -u)
[ "$missing" -eq 0 ] || exit 1

# 4. fetch_verified must exist and must refuse plain http before downloading.
if ! grep -q 'fetch_verified()' "$ROOT/scripts/common.sh"; then
    echo "error: scripts/common.sh does not define fetch_verified()" >&2
    exit 1
fi
if ! grep -q "refusing non-HTTPS download" "$ROOT/scripts/common.sh"; then
    echo "error: fetch_verified() no longer rejects non-HTTPS URLs" >&2
    exit 1
fi

# 5. Report (do not fail on) installers still using the old trust model.
"$ROOT/scripts/audit_installers.sh" | sed -n '1,2p'

echo "OK"
