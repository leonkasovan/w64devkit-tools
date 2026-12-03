#!/bin/bash
# Regenerate pinned digests in checksums.sha256 for artifacts referenced by
# literal `fetch_verified <name> <url>` calls.
#
# This is a maintainer tool, not part of an install. Treat its output as a
# change to review: pinning a digest that came from a compromised mirror only
# records the compromise. Confirm the release notes and, when upstream
# publishes them, cross-check the signature or the published checksum first.
set -u

cd "$(dirname "$0")" || exit 1
MANIFEST=checksums.sha256
TMP=$(mktemp -d "${TMPDIR:-${TEMP:-/tmp}}/w64tools-checksums.XXXXXX") || exit 1
trap 'rm -rf -- "$TMP"' EXIT

failed=0
while read -r name url; do
    case "$name" in
        ''|\$*) continue ;;  # dynamic names are handled by hand
    esac
    case "$url" in
        https://*|'"https://'*) ;;
        *) echo "skip (not https): $name" >&2; continue ;;
    esac
    url=${url%\"}
    url=${url#\"}
    if ! curl --fail --show-error --location --max-time 1800 \
              --proto '=https' --proto-redir '=https' \
              --output "$TMP/$name" "$url"; then
        echo "error: download failed: $name $url" >&2
        failed=1
        continue
    fi
    printf '%s  %s\n' "$(sha256sum "$TMP/$name" | cut -d' ' -f1)" "$name"
done < <(grep -ho 'fetch_verified [^ ]* [^ ]*' install_*.sh | sed 's/^fetch_verified //') \
    | sort -k2 > "$TMP/new.sha256"

if [ ! -s "$TMP/new.sha256" ]; then
    echo "error: no literal fetch_verified calls found" >&2
    exit 1
fi

{
    grep '^#' "$MANIFEST"
    cat "$TMP/new.sha256"
} > "$TMP/manifest.new"
mv "$TMP/manifest.new" "$MANIFEST"
echo "updated $MANIFEST: $(wc -l < "$TMP/new.sha256" | tr -d ' ') entries"
echo "note: entries for dynamically named artifacts were not regenerated" >&2
exit "$failed"
