#!/bin/bash
# Build command for Cloudflare's GitHub integration (Workers Builds or Pages) or
# any clean Linux box.
#   Build command:   bash tools/cloudflare-build.sh
#   Output directory: dist
# Installs what Cloudflare's build image lacks (CMake, Ninja via pip; Emscripten
# via emsdk, pinned), builds the web version, and copies only the three web
# files to dist/. No game data is involved.
set -euo pipefail
EMSDK_VERSION=3.1.74
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

if ! command -v cmake >/dev/null || ! command -v ninja >/dev/null; then
  # some images mark the system Python as externally managed (PEP 668)
  python3 -m pip install --quiet --user cmake ninja 2>/dev/null ||
    python3 -m pip install --quiet --user --break-system-packages cmake ninja
  export PATH="$HOME/.local/bin:$PATH"
fi

if ! command -v emcc >/dev/null; then
  emsdk_dir="$root/.emsdk"
  if [ ! -x "$emsdk_dir/emsdk" ]; then
    git clone --quiet --depth 1 --branch "$EMSDK_VERSION" https://github.com/emscripten-core/emsdk.git "$emsdk_dir"
  fi
  "$emsdk_dir/emsdk" install "$EMSDK_VERSION" >/dev/null
  "$emsdk_dir/emsdk" activate "$EMSDK_VERSION" >/dev/null
  # shellcheck disable=SC1091
  source "$emsdk_dir/emsdk_env.sh" >/dev/null
fi

emcmake cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --parallel
rm -rf dist && mkdir dist
cp build-web/index.html build-web/kaw.js build-web/kaw.wasm dist/
ls -la dist
