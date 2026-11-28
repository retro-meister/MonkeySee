#!/bin/sh
set -e
cd "$(dirname "$0")"
EMSDK_DIR="${EMSDK:-$HOME/emsdk}"
EMSDK_VERSION=7.0.0
WRANGLER_VERSION=4.164.0
if [ ! -f "$EMSDK_DIR/emsdk_env.sh" ]; then
    echo "deploy-web.sh: emsdk not found in $EMSDK_DIR" >&2
    echo "install it with: git clone https://github.com/emscripten-core/emsdk.git $EMSDK_DIR && $EMSDK_DIR/emsdk install $EMSDK_VERSION" >&2
    exit 1
fi
if [ -z "$EMSDK_PYTHON" ] && [ -x /opt/homebrew/bin/python3 ]; then export EMSDK_PYTHON=/opt/homebrew/bin/python3; fi
"$EMSDK_DIR/emsdk" activate "$EMSDK_VERSION" >/dev/null
. "$EMSDK_DIR/emsdk_env.sh" >/dev/null 2>&1
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --target monkeysee
rm -rf build-web/site
mkdir build-web/site
cp build-web/monkeysee.html build-web/site/index.html
cp build-web/monkeysee.js build-web/monkeysee.wasm build-web/site/
cp build-web/monkeysee-icon.svg build-web/monkeysee-icon.ico build-web/site/
npx --yes "wrangler@$WRANGLER_VERSION" pages deploy build-web/site --project-name=monkeysee --branch=main
