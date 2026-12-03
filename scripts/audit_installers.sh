#!/bin/bash
# Report installer supply-chain policy status. Read-only; no network.
#
# Verified   : downloads through fetch_verified() (HTTPS + pinned SHA-256).
# Unverified : still downloads directly with wget/curl. These remain on the
#              pre-existing trust model until they are migrated.
set -u
cd "$(dirname "$0")" || exit 1

verified=0
unverified=0
unverified_list=""

for script in install_*.sh; do
    if grep -q 'fetch_verified' "$script"; then
        verified=$((verified + 1))
    elif grep -qE '(^|[^a-z])wget |(^|[^a-z])curl ' "$script"; then
        unverified=$((unverified + 1))
        unverified_list="$unverified_list $script"
    fi
done

printf 'verified installers:   %d\n' "$verified"
printf 'unverified installers: %d\n' "$unverified"
[ -n "$unverified_list" ] && printf 'unverified:%s\n' "$unverified_list"

if grep -rn 'http://' install_*.sh common.sh >/dev/null 2>&1; then
    echo 'error: plain-http download found' >&2
    grep -rn 'http://' install_*.sh common.sh >&2
    exit 1
fi
exit 0
