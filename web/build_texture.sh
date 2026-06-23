#!/usr/bin/env bash
# Build the Phase 3 texture-pipeline proof to WebAssembly: the engine's real
# PAA/PAC decoder (-> RGBA8888) + PBO bank reader, for upload to a WebGL2 texture.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/web_env.sh"
OUT="$ROOT/web/dist"
mkdir -p "$OUT"

: "${OPT:=-O0}"

INCLUDES=( -I "$ROOT/engine" -I "$ROOT/web/thirdparty/spdlog/include" )

# Whole IO layer except Windows-only / Win32-OVERLAPPED / SDL-clipboard / non-default preproc.
mapfile -t IO_SOURCES < <(find "$ROOT/engine/Poseidon/IO" -name '*.cpp' \
  ! -name '*_win.cpp' \
  ! -name 'FileOverlapped.cpp' \
  ! -name 'QStreamExt.cpp' \
  ! -name 'ParamFileUsePreprocC.cpp')

SOURCES=(
  "$ROOT/web/src/texture_bridge.cpp"
  "$ROOT/web/src/data_bridge.cpp"            # listPbo / parseConfigBin (find .paa entries)
  "$ROOT/web/src/evaluator_runtime_web.cpp"

  # PAA/PAC decoder (DXT + ARGB -> RGBA8888) + the PAC container parser it calls
  "$ROOT/engine/Poseidon/Graphics/Textures/PAADecoder.cpp"
  "$ROOT/engine/Poseidon/Graphics/Rendering/Font/Pactext.cpp"
  "$ROOT/engine/Poseidon/Graphics/Rendering/ColorsP.cpp"   # HBlackP color constant

  # SQF evaluator — ParamFile's eval machinery depends on it
  "$ROOT/engine/Evaluator/express.cpp"
  "$ROOT/engine/Evaluator/EvalState.cpp"
  "$ROOT/engine/Evaluator/EvaluatorHost.cpp"
  "$ROOT/engine/Evaluator/SqsRunner.cpp"
  "$ROOT/engine/Evaluator/Validate.cpp"
  "$ROOT/engine/Evaluator/MockObjects.cpp"
  "$ROOT/engine/Random/randomGen.cpp"

  # Foundation closure
  "$ROOT/engine/Poseidon/Foundation/Framework/AppFrame.cpp"
  "$ROOT/engine/Poseidon/Foundation/Memory/FastAlloc.cpp"
  "$ROOT/engine/Poseidon/Foundation/Common/Platform.cpp"

  "${IO_SOURCES[@]}"
)

EXTRA_SOURCES=(
)

CXXFLAGS=(
  -std=c++20 "$OPT"
  -DHAS_CLOCK_GETTIME
  -Wno-varargs
  -include "$ROOT/engine/Poseidon/Foundation/PoseidonPCH.hpp"
  "${INCLUDES[@]}"
)

LINKFLAGS=(
  -lembind
  -sMODULARIZE=1
  -sEXPORT_NAME=PoseidonTexture
  -sENVIRONMENT=web,node
  -sALLOW_MEMORY_GROWTH=1
  -sFORCE_FILESYSTEM=1
  # The engine's PAA LZW decoder (LoadPaaBin16 + DecodeLZW) nests two ~4 KB
  # text_buf[] stack arrays; Emscripten's 64 KB default stack overflows on the
  # deep decode call chain. Bump it.
  -sSTACK_SIZE=4194304
  -sEXPORTED_RUNTIME_METHODS=['FS','ccall']
)

echo "== Compiling texture proof (${#SOURCES[@]} core + ${#EXTRA_SOURCES[@]} extra; IO: ${#IO_SOURCES[@]}) =="
em++ "${CXXFLAGS[@]}" "${SOURCES[@]}" "${EXTRA_SOURCES[@]}" "${LINKFLAGS[@]}" \
  -o "$OUT/poseidon_texture.js"

echo "== Built: $OUT/poseidon_texture.{js,wasm} =="
ls -la "$OUT"/poseidon_texture.*
