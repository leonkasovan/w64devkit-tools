#!/bin/bash
set -e
#deps: none
#desc: MPEG audio decoder
#version: 1.33.5
#name: mpg123

source "$(dirname "$0")/common.sh"
skip_if_installed "libmpg123" "$INSTALL_PREFIX/lib/libmpg123.a" "mpg123"

wget http://www.mpg123.de/download/mpg123-1.33.5.tar.bz2 -O mpg123-1.33.5.tar.bz2
tar -xjf mpg123-1.33.5.tar.bz2

# The app runs install scripts with scripts/ as the working directory, so a
# failed build would otherwise leave the unpacked tree behind and the next run
# would silently reuse it. Clean up on any exit.
WORK_DIR=$(pwd)
trap 'cd "$WORK_DIR" 2>/dev/null; rm -rf "mpg123-1.33.5" "mpg123-1.33.5.tar.bz2"' EXIT

(
  cd mpg123-1.33.5
  mkdir -p /tmp
  # Cache tool paths for autotools (avoids PATH format issues with MSYS2)
  export ac_cv_path_GREP="$(command -v grep)"
  export ac_cv_path_EGREP="$(command -v grep) -E"
  export ac_cv_path_FGREP="$(command -v grep) -F"
  export ac_cv_prog_AWK="$(command -v awk)"
  export ac_cv_path_SED="$(command -v sed)"
  # Set LD and other binutils env vars directly (libtool checks $LD first)
  export LD="$(command -v ld)"
  export AR="$(command -v ar)"
  export AS="$(command -v as)"
  export DLLTOOL="$(command -v dlltool)"
  export NM="$(command -v nm)"
  export OBJDUMP="$(command -v objdump)"
  export RANLIB="$(command -v ranlib)"
  export STRIP="$(command -v strip)"
  # --disable-dependency-tracking is required, not an optimisation. With
  # dependency tracking on, every object's rule compiles to a .Tpo then does
  # `mv -f ... .Tpo ... .Plo`, and 196 of those renames share one .deps
  # directory. Under `make -jN` on Windows they collide:
  #   mv: can't rename 'src/libmpg123/.deps/libmpg123_la-icy.Tpo': Permission denied
  #   make: *** [Makefile:4436: src/libmpg123/libmpg123_la-icy.lo] Error 1
  # Disabling tracking rewrites those recipes as comments, so nothing races.
  ./configure CC=gcc --build=$(gcc -dumpmachine) --host=$(gcc -dumpmachine) --prefix="$INSTALL_PREFIX" --enable-static --disable-shared --disable-components --enable-libmpg123 --with-gnu-ld --disable-dependency-tracking CFLAGS="-O2 -DNDEBUG" LDFLAGS="-s"
  # Serial make for the same reason: parallel libtool invocations also contend
  # for the same .libs/*.o paths. This package is small enough that -jN buys
  # little, so the stability is worth more than the wall-clock.
  make
  make install
)
echo "Test: pkg-config --cflags --libs libmpg123"
