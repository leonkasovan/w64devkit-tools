#!/bin/bash
set -e
#deps: none
#desc: Command-line JSON processor (jq.exe)
#version: 1.7.1
#name: jq

source "$(dirname "$0")/common.sh"
skip_if_installed "jq" "$INSTALL_PREFIX/bin/jq.exe" "jq"

make_workdir jq
fetch_verified jq-1.7.1.tar.gz https://github.com/jqlang/jq/releases/download/jq-1.7.1/jq-1.7.1.tar.gz
tar -xf jq-1.7.1.tar.gz
TC=$(toolchain_dir)
(
  cd jq-1.7.1
  # The app runs scripts with w64devkit's busybox ash, which parses PATH as
  # colon-separated while the app passes a Windows (semicolon) PATH. Point
  # configure at the tools explicitly and skip host-type autodetection.
  export ac_cv_path_SED="$(command -v sed)"
  export ac_cv_path_GREP="$(command -v grep)"
  export ac_cv_path_EGREP="$(command -v grep) -E"
  export ac_cv_path_FGREP="$(command -v grep) -F"
  export ac_cv_prog_AWK="$(command -v awk)"
  export SHELL="$(command -v sh)"
  export LD="$(command -v ld)"
  export AR="$(command -v ar)"
  export AS="$(command -v as)"
  export DLLTOOL="$(command -v dlltool)"
  export NM="$(command -v nm)"
  export OBJDUMP="$(command -v objdump)"
  export RANLIB="$(command -v ranlib)"
  export STRIP="$(command -v strip)"
  # GCC 14+ defaults to C23 where () means "no params", breaking oniguruma's
  # K&R-style function pointers (ANYARGS, st.h). Force C17 to avoid this.
  CFLAGS="-std=gnu17 $CFLAGS"
  ./configure --prefix="$INSTALL_PREFIX" --build=x86_64-w64-mingw32 \
      CFLAGS="-O2 -DNDEBUG $CFLAGS" \
      LDFLAGS="-s" \
      --host=x86_64-w64-mingw32 \
      --disable-docs \
      --with-oniguruma=builtin \
      CC="$TC/gcc" \
      GREP="$(command -v grep)" \
      EGREP="$(command -v grep) -E" \
      FGREP="$(command -v grep) -F" \
      AWK="$(command -v awk)" \
      SED="$(command -v sed)" \
      SHELL="$(command -v sh)" \
      CONFIG_SHELL="$(command -v sh)"
  make -j"$(nproc)"
  make install
)
echo "Test: \"$INSTALL_PREFIX\"/bin/jq.exe --version"
