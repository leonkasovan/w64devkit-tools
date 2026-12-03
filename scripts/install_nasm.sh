#!/bin/bash
set -e
#deps: none
#desc: Netwide Assembler (nasm.exe)
#version: 3.02
#name: nasm

source "$(dirname "$0")/common.sh"
skip_if_installed "nasm" "$INSTALL_PREFIX/bin/nasm.exe" "nasm"

make_workdir nasm
fetch_verified nasm-3.02.tar.gz https://www.nasm.us/pub/nasm/releasebuilds/3.02/nasm-3.02.tar.gz
tar -xf nasm-3.02.tar.gz
TC=$(toolchain_dir)
(
  cd nasm-3.02
  # The app runs scripts with w64devkit's busybox ash, which parses PATH as
  # colon-separated while the app passes a Windows (semicolon) PATH. Point
  # configure at the tools explicitly and skip host-type autodetection.
  # The toolchain comes from PATH, never from the install destination, which
  # may be a directory this account does not own.
  ./configure --prefix="$INSTALL_PREFIX" --build=x86_64-w64-mingw32 \
      CC="$TC/gcc" \
      AR="$TC/ar" \
      RANLIB="$TC/ranlib" \
      STRIP="$TC/strip" \
      CFLAGS="-O2 -DNDEBUG" \
      LDFLAGS="-s"
  make -j"$(nproc)"
  make install
)
echo "Test: \"$INSTALL_PREFIX\"/bin/nasm.exe -v"
