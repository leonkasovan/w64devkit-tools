#!/bin/bash
set -e

# Resolve dependencies from the prefix under test, not ambient state.
. "$(dirname "$0")/common.sh"
#deps: none
#desc: Installer download verification refuses bad URLs and bad digests (offline)

ROOT=$(cd "$SOURCE_DIR/.." && pwd)
[ -f "$ROOT/scripts/common.sh" ] || { echo "error: scripts/common.sh missing" >&2; exit 1; }

tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/scripts" "$tmp/bin"
cp "$ROOT/scripts/common.sh" "$tmp/scripts/common.sh"

printf 'verified payload' > "$tmp/payload.bin"
good=$(sha256sum "$tmp/payload.bin" | cut -d' ' -f1)
bad=$(printf 'wrong' | sha256sum | cut -d' ' -f1)

# Stub curl: ignore the URL and hand back the fixture, so the checksum and URL
# policy can be exercised without any network access.
cat > "$tmp/bin/curl" <<'STUB'
#!/bin/sh
out=""
while [ $# -gt 0 ]; do
    case "$1" in
        --output|-o) out="$2"; shift 2 ;;
        *) shift ;;
    esac
done
[ -n "$out" ] || exit 1
cp "$STUB_SOURCE" "$out"
STUB
chmod +x "$tmp/bin/curl"

cat > "$tmp/scripts/case.sh" <<'CASE'
#!/bin/sh
set -e
. "$(dirname "$0")/common.sh"
fetch_verified payload.bin "$1"
CASE
chmod +x "$tmp/scripts/case.sh"

manifest() { printf '%s  payload.bin\n' "$1" > "$tmp/scripts/checksums.sha256"; }

run_case() { # name digest url expected_pattern
    local name="$1" digest="$2" url="$3" pattern="$4" output status
    manifest "$digest"
    rm -f "$tmp/scripts/payload.bin"
    set +e
    output=$(cd "$tmp/scripts" && PATH="$tmp/bin:$PATH" STUB_SOURCE="$tmp/payload.bin" \
             ./case.sh "$url" 2>&1)
    status=$?
    set -e
    if ! printf '%s' "$output" | grep -q "$pattern"; then
        echo "error: $name: unexpected output: $output" >&2
        exit 1
    fi
    printf '  %-28s status=%d %s\n' "$name" "$status" \
           "$(printf '%s' "$output" | head -1)"
}

# 1. Correct digest and HTTPS: accepted.
manifest "$good"
rm -f "$tmp/scripts/payload.bin"
( cd "$tmp/scripts" && PATH="$tmp/bin:$PATH" STUB_SOURCE="$tmp/payload.bin" \
  ./case.sh https://example.invalid/payload.bin ) || {
    echo "error: valid HTTPS download with a matching digest was rejected" >&2; exit 1; }
cmp -s "$tmp/scripts/payload.bin" "$tmp/payload.bin" || {
    echo "error: accepted output does not match the fixture" >&2; exit 1; }
echo "  accepted verified https download"

# 2. Digest mismatch: rejected before use.
run_case "digest mismatch" "$bad" "https://example.invalid/payload.bin" "checksum mismatch"
[ ! -f "$tmp/scripts/payload.bin" ] || { echo "error: mismatched payload was kept" >&2; exit 1; }

# 3. Plain HTTP: rejected.
run_case "plain http" "$good" "http://example.invalid/payload.bin" "refusing non-HTTPS"

# 4. No pinned digest: rejected.
manifest ""
run_case "missing digest" "" "https://example.invalid/payload.bin" "no pinned digest"

# 5. work directory helper creates a private directory and cleans it up.
cat > "$tmp/scripts/workdir_case.sh" <<'WD'
#!/bin/sh
set -e
. "$(dirname "$0")/common.sh"
make_workdir unittest
[ -d "$WORK_DIR" ] || exit 1
printf '%s\n' "$WORK_DIR" > "$MARKER"
WD
chmod +x "$tmp/scripts/workdir_case.sh"
( cd "$tmp/scripts" && MARKER="$tmp/marker" PATH="$tmp/bin:$PATH" ./workdir_case.sh )
wd=$(cat "$tmp/marker")
[ -n "$wd" ] && [ ! -d "$wd" ] || { echo "error: make_workdir left $wd behind" >&2; exit 1; }
echo "  make_workdir created and removed a private directory"

echo "OK"
