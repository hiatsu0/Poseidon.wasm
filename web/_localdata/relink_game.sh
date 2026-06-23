#!/usr/bin/env bash
# Relink the web game wasm AND apply the post-link patches that the raw em++ output
# doesn't include. Use this instead of a bare em++ relink so the patches are never
# forgotten (they were the difference between clicky and clean menu music).
#
# Run from the CWR repo root after `source web_env.sh`:
#   bash web/_localdata/relink_game.sh
set -euo pipefail
cd "$(git rev-parse --show-toplevel 2>/dev/null || echo .)" 2>/dev/null || true
cd web/build-engine

# -O2: the link-level optimization level gates Binaryen wasm-opt AND auto-drops
# ASSERTIONS/STACK_OVERFLOW_CHECK. All objects are also compiled -O2; both matter.
# INITIAL_MEMORY=1GB so mid-game WebAssembly.Memory.grow stalls never trigger
# (152MB preloaded data + engine heap exceeds 512MB); growth stays on as a safety net.
em++ -O2 app/*.o -Wl,--whole-archive libPoseidonWeb.a gl33/*.o -Wl,--no-whole-archive \
  --use-port=sdl3 --use-port=vorbis --use-port=ogg --use-port=freetype -lopenal \
  -sFULL_ES3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
  -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=1073741824 -sMAXIMUM_MEMORY=2147483648 \
  -sERROR_ON_UNDEFINED_SYMBOLS=0 -sSTACK_SIZE=8388608 -sFORCE_FILESYSTEM=1 \
  -sENVIRONMENT=web -o ../dist/game.js

# Raise emscripten OpenAL's audio scheduling lookahead 0.1s -> 0.5s as insurance
# against scheduling gaps during main-thread stalls. (The menu-music clicking was
# actually fixed by matching the AudioContext rate to 44100; this is belt-and-
# suspenders.) -E + optional leading 0 so it matches BOTH the unminified "0.1" and
# the -O2-minified ".1" forms.
sed -i -E 's/(QUEUE_LOOKAHEAD:)0?\.1/\10.5/' ../dist/game.js

echo "relink OK + lookahead patched: $(grep -oE 'QUEUE_LOOKAHEAD:[0-9.]+' ../dist/game.js | head -1)  (wasm $(du -h ../dist/game.wasm | cut -f1))"
echo "REMINDER: bump window.CWR_BUILD in web/game.html so reloads fetch the new wasm."
