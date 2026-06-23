#!/usr/bin/env bash
# Build the Phase 2 cooperative-main-loop scaffold to WebAssembly.
# SDL3 (Emscripten port) + WebGL2 (GLES3) + emscripten_set_main_loop.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/web_env.sh"
OUT="$ROOT/web/dist"
mkdir -p "$OUT"

: "${OPT:=-O2}"

em++ -std=c++20 "$OPT" \
  "$ROOT/web/src/loop_scaffold.cpp" \
  --use-port=sdl3 \
  -sFULL_ES3 \
  -sMIN_WEBGL_VERSION=2 \
  -sMAX_WEBGL_VERSION=2 \
  -sALLOW_MEMORY_GROWTH=1 \
  -sENVIRONMENT=web \
  -o "$OUT/loop.js"

echo "== Built: $OUT/loop.{js,wasm} =="
ls -la "$OUT"/loop.*
