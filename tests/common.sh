#!/bin/bash
# Shared preamble for tests/test_*.sh.
#
# The app passes the selected install prefix as $1. Resolve dependencies from
# that prefix only: inherited pkg-config state can otherwise make a smoke test
# pass against a different installation than the one under test.
#
# Sourced, never executed, so it must not call `exit` at top level.

SOURCE_DIR=$(cd "$(dirname "$0")" && pwd)
export SOURCE_DIR

TEST_PREFIX="${1:-C:/w64devkit}"
TEST_PREFIX="${TEST_PREFIX//\\//}"

PKG_CONFIG_LIBDIR="${TEST_PREFIX}/lib/pkgconfig:${TEST_PREFIX}/share/pkgconfig"
export PKG_CONFIG_LIBDIR
unset PKG_CONFIG_PATH PKG_CONFIG_SYSROOT_DIR 2>/dev/null || true

case ":${PATH}:" in
    *":${TEST_PREFIX}/bin:"*) ;;
    *) PATH="${TEST_PREFIX}/bin:${PATH}"; export PATH ;;
esac

# Fail on a missing module instead of letting `$(pkg-config ...)` expand to an
# empty string and producing a confusing compiler error.
require_pkg_config() {
    local module
    for module in "$@"; do
        if ! pkg-config --exists "$module"; then
            printf 'error: %s not found in %s\n' "$module" "$TEST_PREFIX" >&2
            exit 1
        fi
    done
}

# Private working directory: fixtures and binaries from an earlier run can no
# longer be mistaken for the output of this one.
test_workdir() {
    local label="${1:-w64test}"
    local base="${TMPDIR:-${TEMP:-/tmp}}"
    TEST_WORK_DIR=$(mktemp -d "$base/$label.XXXXXX") || {
        printf 'error: cannot create a work directory under %s\n' "$base" >&2
        exit 1
    }
    # shellcheck disable=SC2064
    trap 'cd / 2>/dev/null; rm -rf -- "$TEST_WORK_DIR"' EXIT
    cd "$TEST_WORK_DIR" || exit 1
}
