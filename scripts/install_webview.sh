#!/bin/bash
set -e
#deps: none
#desc: Tiny cross-platform webview UI (WebView2 backend)
#version: 0.12.0
#name: webview

source "$(dirname "$0")/common.sh"
skip_if_installed "webview" "$INSTALL_PREFIX/lib/libwebview.a" "webview"

# Pinned to the release tag: tracking a branch tip means the downloaded bytes
# change without any reviewed change in this repository.
make_workdir webview
fetch_verified webview-0.12.0.zip https://github.com/webview/webview/archive/refs/tags/0.12.0.zip
unzip -qo webview-0.12.0.zip
cmake -S webview-0.12.0 -B build-webview -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_DO_STRIP=1 -DWEBVIEW_BUILD_SHARED_LIBRARY=OFF -DWEBVIEW_BUILD_STATIC_LIBRARY=ON -DWEBVIEW_BUILD_TESTS=OFF -DWEBVIEW_BUILD_EXAMPLES=OFF -DWEBVIEW_BUILD_DOCS=OFF -DWEBVIEW_USE_COMPAT_MINGW=ON
cmake --build build-webview --parallel
cmake --install build-webview
echo "Test: ls $INSTALL_PREFIX/lib/libwebview.a $INSTALL_PREFIX/include/webview/webview.h"
