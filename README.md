# w64devkit-tools

A native Windows GUI application (libui-ng) for managing and installing libraries into a [w64devkit](https://github.com/skeeto/w64devkit) environment.

## Features

- Browse 50+ libraries (zlib, SDL2, curl, freetype, opus, etc.)
- Automatic dependency resolution and topological install order
- Installs to a user-specified prefix (default: `C:/w64devkit`)
- The install prefix must be a w64devkit folder: its `bin\sh.exe` (shipped with
  w64devkit) is the shell used for every script. There is no separate toolchain field;
  the prefix is verified at startup, on every edit, and again before each job.
- Tracks installed libraries per prefix in `res/installed.ini` (with versions)
- Streaming output display during script execution, with a bounded backlog
- Cancellable jobs: closing the window stops the child process tree and waits for the
  worker before tearing down the UI

## Downloads and verification

Installers that use `scripts/common.sh`'s `fetch_verified()` download over HTTPS and
refuse to extract, build, or install anything whose SHA-256 does not match the pinned
value in `scripts/checksums.sha256`. Builds happen in a private per-run work directory,
so an interrupted run cannot feed its leftovers into the next one.

Not every installer has been migrated yet. `scripts/audit_installers.sh` reports the
ones still downloading directly with `wget`/`curl`; those are checksum-format checks
only and remain on the older trust model. `make check` runs the offline checks
(shell syntax, the app's `--self-test`, and the installer policy audit).

## Building

Requires [w64devkit](https://github.com/skeeto/w64devkit) (MinGW-w64 + make).

```sh
make -j4                        # Release build (stripped)

make -j4 config=Debug           # Debug build (-g, -DDEBUG, no strip)
make check                      # offline checks
make clean                      # rm -rf build/
```

When the executable starts it checks `<prefix>/bin\sh.exe`. If it is missing, the
output pane explains what is wrong and the Install/Build buttons stay disabled until a
valid w64devkit folder is entered.

Intermediate objects live in `build/Release/` or `build/Debug/`, so switching
configurations never reuses objects built with different flags.

This compiles the libui-ng bundled library and links the executable.

## Usage

```sh
./w64devkit-tools.exe
```

1. Select the folder that contains w64devkit (`bin\sh.exe` must exist there)
2. Optionally change the install prefix (checked when the app starts and on edit)
3. Select the libraries to install via the checkboxes
4. Click **Install Selected**
5. Output appears in real-time as each install script runs

### Adding a new library

Create `scripts/install_<name>.sh` with these metadata headers:

```sh
#!/bin/bash
#deps: <dependency names, space or comma separated>
#desc: Short description
#version: x.y.z
#name: Display Name
```

Then source the shared preamble and call the skip check:

```sh
source "$(dirname "$0")/common.sh"
skip_if_installed "<pkgconfig_name>" "$INSTALL_PREFIX/lib/lib<name>.a" "<display_name>"

make_workdir <name>
fetch_verified <artifact-name> https://example.invalid/<artifact-name>
```

Add the artifact's SHA-256 to `scripts/checksums.sha256` (see
`scripts/update_checksums.sh`) and review that change like any other dependency bump.

The script receives two arguments: the install prefix (`$1`) and a force-update flag (`$2`, `"true"` or `"false"`). These are parsed by `common.sh` into `$INSTALL_PREFIX` and `$FORCE_UPDATE`. Exit 0 on success.

## Project structure

```
├── main.cpp           — GUI application (incl. --self-test mode)
├── Makefile           — Build system (make / make check)
├── libui-ng/          — Bundled libui-ng source
├── scripts/           — Per-library install shell scripts
│   ├── common.sh      — Shared preamble (sourced by all install scripts)
│   ├── checksums.sha256 — Pinned artifact digests
│   ├── update_checksums.sh — Maintainer tool to refresh digests
│   └── audit_installers.sh — Report verified vs unverified installers
├── tests/             — Smoke tests plus tests/common.sh preamble
└── res/               — Resources (icon, manifest, rc, installed.ini)
```

## Known gaps

- 41 installers still download without pinned digests (see the audit script).
- The Go installer merges the distribution into the prefix with `cp -rf`, so files
  retired by a newer Go release are not removed. A versioned `GOROOT` layout would fix
  this but changes where `go.exe` lives.
- Only the x86_64 artifacts are pinned for Go and ripgrep; other host architectures
  fail closed with a "no pinned digest" error.
