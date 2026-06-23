#!/usr/bin/env bash
# Build the populated-world proof: WRP terrain + object placements + P3D models +
# PAA textures, all in one WASM module (for WebGL2 instanced rendering).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/web_env.sh"
OUT="$ROOT/web/dist"
mkdir -p "$OUT"

: "${OPT:=-O0}"

INCLUDES=( -I "$ROOT/engine" -I "$ROOT/engine/PoseidonFormats" -I "$ROOT/web/thirdparty/spdlog/include" )

mapfile -t IO_SOURCES < <(find "$ROOT/engine/Poseidon/IO" -name '*.cpp' \
  ! -name '*_win.cpp' ! -name 'FileOverlapped.cpp' ! -name 'QStreamExt.cpp' ! -name 'ParamFileUsePreprocC.cpp')

SOURCES=(
  "$ROOT/web/src/world_bridge.cpp"
  "$ROOT/web/src/evaluator_runtime_web.cpp"

  # WRP world reader + P3D loaders (C-API)
  "$ROOT/engine/Poseidon/World/Terrain/WrpReader.cpp"
  "$ROOT/engine/PoseidonFormats/PoseidonFormats.cpp"
  "$ROOT/engine/Poseidon/Asset/Formats/BISBinaryStream.cpp"
  "$ROOT/engine/Poseidon/Asset/Formats/Common/FormatDetector.cpp"
  "$ROOT/engine/Poseidon/Foundation/Framework/PoTime.cpp"

  # PAA decoder
  "$ROOT/engine/Poseidon/Graphics/Textures/PAADecoder.cpp"
  "$ROOT/engine/Poseidon/Graphics/Rendering/Font/Pactext.cpp"
  "$ROOT/engine/Poseidon/Graphics/Rendering/ColorsP.cpp"

  # SQF evaluator (ParamFile eval machinery)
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

CXXFLAGS=(
  -std=c++20 "$OPT"
  -DHAS_CLOCK_GETTIME
  -Wno-varargs -Wno-c++11-narrowing
  -include "$ROOT/engine/Poseidon/Foundation/PoseidonPCH.hpp"
  "${INCLUDES[@]}"
)

LINKFLAGS=(
  -lembind
  -sMODULARIZE=1
  -sEXPORT_NAME=PoseidonWorld
  -sENVIRONMENT=web,node
  -sALLOW_MEMORY_GROWTH=1
  -sFORCE_FILESYSTEM=1
  -sSTACK_SIZE=8388608
  -sEXPORTED_RUNTIME_METHODS=['FS','ccall']
  -Wl,--error-limit=0
)

echo "== Compiling world proof (${#SOURCES[@]} core; IO: ${#IO_SOURCES[@]}) =="
em++ "${CXXFLAGS[@]}" "${SOURCES[@]}" "${LINKFLAGS[@]}" -o "$OUT/poseidon_world.js"

echo "== Built: $OUT/poseidon_world.{js,wasm} =="
ls -la "$OUT"/poseidon_world.*
