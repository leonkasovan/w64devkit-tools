#!/bin/bash
# common.sh - Shared preamble for w64devkit install scripts
# Source this at the top of each install_*.sh script.
# Provides: INSTALL_PREFIX, FORCE_UPDATE, skip_if_installed(),
#           die(), make_workdir(), fetch_verified(), scope_pkg_config(),
#           toolchain_dir()

INSTALL_PREFIX="${1:-C:/w64devkit}"
FORCE_UPDATE="${2:-false}"

# Print a message to stderr and abort the install.
die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

skip_if_installed() {
    local pkgconfig_name="$1"
    local lib_path="$2"
    local display_name="$3"

    local pc_dir prefix_norm pc_norm
    if [ "$FORCE_UPDATE" != "true" ]; then
        prefix_norm=$(printf '%s' "$INSTALL_PREFIX" | tr '\\' '/' | sed 's:/*$::')
        pc_dir=$(pkg-config --variable=pcfiledir "$pkgconfig_name" 2>/dev/null || true)
        pc_norm=$(printf '%s' "$pc_dir" | tr '\\' '/' | tr '[:upper:]' '[:lower:]')
        prefix_norm=$(printf '%s' "$prefix_norm" | tr '[:upper:]' '[:lower:]')

        # A package found through inherited pkg-config paths is not evidence
        # that it is installed in this selected prefix.
        case "$pc_norm/" in
            "$prefix_norm/lib/pkgconfig/"*|"$prefix_norm/share/pkgconfig/"*)
                echo "[SKIPPED] $display_name already installed"
                exit 0
                ;;
        esac

        if [ -f "$lib_path" ]; then
            echo "[SKIPPED] $display_name already installed"
            exit 0
        fi
    fi
}

# Create a private, unique working directory and clean it on every exit path.
# Scripts run with scripts/ as the working directory, so downloading and
# extracting there let an interrupted run leave a tree that the next run
# silently reused. Building in a fresh directory removes that stale-input path
# and stops two concurrent installs from sharing archives or object files.
make_workdir() {
    local label="${1:-w64tools}"
    local base="${TMPDIR:-${TEMP:-/tmp}}"
    WORK_DIR=$(mktemp -d "$base/$label.XXXXXX") || die "cannot create a work directory under $base"
    # shellcheck disable=SC2064  # expand WORK_DIR now, on purpose
    trap 'cd / 2>/dev/null; rm -rf -- "$WORK_DIR"' EXIT
    cd "$WORK_DIR" || die "cannot enter $WORK_DIR"
}

# Look up a pinned digest in scripts/checksums.sha256.
pinned_digest() {
    local name="$1"
    local manifest
    manifest="$(dirname "$0")/checksums.sha256"
    [ -f "$manifest" ] || return 1
    awk -v name="$name" '$2 == name { print $1; exit }' "$manifest"
}

# fetch_verified <manifest-name> <https-url> [output-name]
# Downloads over HTTPS and refuses to continue unless the SHA-256 of the bytes
# matches the pinned value. Verification happens before anything is extracted,
# built, or executed.
fetch_verified() {
    local name="$1"
    local url="$2"
    local output="${3:-$1}"
    local expected actual

    case "$url" in
        https://*) ;;
        *) die "refusing non-HTTPS download: $url" ;;
    esac

    expected=$(pinned_digest "$name") || true
    [ -n "$expected" ] || die "no pinned digest for '$name' in scripts/checksums.sha256"

    if command -v curl >/dev/null 2>&1; then
        curl --fail --show-error --location --max-time 1800 \
             --proto '=https' --proto-redir '=https' \
             --output "$output" "$url" || die "download failed: $url"
    else
        wget --output-document="$output" "$url" || die "download failed: $url"
    fi

    command -v sha256sum >/dev/null 2>&1 || die "sha256sum is required to verify $name"
    actual=$(sha256sum "$output" | cut -d' ' -f1) || die "cannot hash $output"
    if [ "$actual" != "$expected" ]; then
        # Remove the rejected bytes so no later step can pick them up.
        rm -f -- "$output"
        die "checksum mismatch for $name (expected $expected, got $actual)"
    fi
}

# Constrain pkg-config to the selected prefix. Without this, a build or a
# self-check can quietly pick up metadata from another installation.
scope_pkg_config() {
    PKG_CONFIG_LIBDIR="$INSTALL_PREFIX/lib/pkgconfig:$INSTALL_PREFIX/share/pkgconfig"
    export PKG_CONFIG_LIBDIR
    unset PKG_CONFIG_PATH PKG_CONFIG_SYSROOT_DIR 2>/dev/null || true
}

# Directory holding the trusted toolchain, resolved from PATH rather than from
# the install destination. Using <prefix>/bin as the compiler would make a
# writable destination part of the trusted code path.
toolchain_dir() {
    local gcc_path
    gcc_path=$(command -v gcc) || die "gcc not found; put a w64devkit toolchain on PATH"
    case "$gcc_path" in
        */*) printf '%s\n' "${gcc_path%/*}" ;;
        *) printf '.\n' ;;
    esac
}
