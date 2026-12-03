# w64devkit-tools

Windows-only native GUI (libui-ng) app for managing C/C++ library installs into w64devkit prefixes.

## Build

```sh
make -j4                          # release (stripped, static, -mwindows)
make -j4 config=Debug             # debug (-g, -DDEBUG)
make check                        # offline checks: shell syntax, self test, installer policy
make clean                        # rm -rf build/
```

Requires MinGW-w64 (w64devkit). **Cannot build on Linux/macOS** — bundled libui-ng only has a `windows/` backend.

## Architecture

- **Single source file:** `main.cpp` (~1500 lines) — the entire app, including a
  non-interactive `--self-test=<logfile>` mode used by `make check`.
- **57 install scripts:** `scripts/install_*.sh` — each must have these headers:
  `#deps:`, `#desc:`, `#version:`, `#name:`. Use `#deps: none` if none.
  All scripts source `scripts/common.sh` for shared argument parsing and the
  `skip_if_installed()` helper — never duplicate that boilerplate.
- **Shared preamble:** `scripts/common.sh` — provides `INSTALL_PREFIX`, `FORCE_UPDATE`,
  `skip_if_installed(pkgconfig_name, lib_path, display_name)`, plus
  `die`, `make_workdir`, `fetch_verified`, `scope_pkg_config`, `toolchain_dir`.
- **Pinned digests:** `scripts/checksums.sha256`. Every artifact passed to
  `fetch_verified()` must have an entry; a missing entry aborts the install.
- **Test wrappers:** `tests/test_*.sh` (53) with `tests/common.sh` for prefix-scoped
  `pkg-config`, `require_pkg_config`, and `test_workdir`.
- **Default prefix** (hardcoded): `C:/w64devkit`. The prefix must be a w64devkit folder:
  `<prefix>/bin/sh.exe` is the shell for every script, checked at startup, on edit, and
  before each job. There is no separate toolchain setting.
- **Installed tracking:** `res/installed.ini` (gitignored). Format:
  `<canonical-prefix>=name@version name@version ...`, one line per prefix, written
  under a `.lock` file with an atomic replace.

## Quirks

- No lint, typecheck, or CI/CD. `make check` and the Test tab are the only checks;
  the Test tab runs `tests/test_*.sh` manually.
- Fully statically linked (`-static -static-libgcc -static-libstdc++`).
- Build artifacts (`build/`) and `*.exe` are gitignored, not tracked.
- Output pane trims at ~25K chars to 20K + `"--- trimmed (output limit) ---"`.
  The worker→UI backlog is separately bounded (256 KiB) and dropped output is
  announced in the pane.
- `Force Update` checkbox skips the "already installed" check.
- Dep names in `#deps:` headers are validated against known libraries at startup;
  unknown deps print a warning to stderr.
- Each install script sources `scripts/common.sh` which reads `$1` (prefix) and `$2`
  (force update flag).
- One job at a time. Closing the window during a job requests cancellation, kills the
  child process tree (job object), and exits once the worker has stopped.
- Installers that still download directly with `wget`/`curl` are listed by
  `scripts/audit_installers.sh`; they are not yet on the pinned-digest path.

## Installer rules

- Download only through `fetch_verified <name> <https-url>`; never add a plain-http
  fallback. Pin the digest in `scripts/checksums.sha256` (maintainer tool:
  `scripts/update_checksums.sh`) after reviewing the upstream release.
- Build inside `make_workdir <label>`; never reuse an archive or source tree that was
  already present.
- Scope dependency lookups with `scope_pkg_config`, and take compilers from
  `toolchain_dir` rather than `$INSTALL_PREFIX/bin`.
- Publish only after validation: build/install into a staging directory when the
  package needs post-install metadata fixes (see `install_flac.sh`).

## Headless runner

`w64devkit-tools.exe --run-script=<file> --log=<file> [--prefix=<dir>]
[--cancel-after-ms=<n>]` runs one script through the same process runner as the GUI,
without a window. The prefix must contain `bin/sh.exe`; `--toolchain` is accepted but
ignored (kept only so older invocations do not break). Exit status: `0` ok, `1` script
failed, `2` usage/launch error, `3` cancelled, `4` runtime failure. The log ends
with `job: N process(es) still running at end`, which surfaces leaked
descendants. `tests/test_runner.sh` drives it (exit codes, streaming, paths with
spaces, cancellation, invalid-prefix rejection) and needs `C:/w64devkit/bin/sh.exe`.

## Process cleanup limit

Each child is created suspended and assigned to a Windows job object with
`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. Cancelling or finishing a job terminates
the job object, which kills the whole assigned tree, including grandchildren
started by a shell. A process that leaves the job (for example breakaway, when
the enclosing job allows it) stops being covered; no job-based scheme can
prevent that, so do not point the prefix/toolchain at a directory whose scripts
you do not trust.

## Installed-state key

The `res/installed.ini` key is a *normalized* spelling of the prefix (forward
slashes, ASCII lower case, no trailing separator). It is not a filesystem
identity: a junction, a mapped drive, or a different casing can still name the
same directory. Records carry versions (`name@version`), so an older recorded
version no longer suppresses an install.
