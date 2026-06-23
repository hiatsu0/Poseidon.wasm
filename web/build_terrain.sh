#!/usr/bin/env bash
# Build the terrain proof to WebAssembly: the engine's WRP world reader (OPRW/RVW)
# extracting the demo island's heightmap + surface textures, for WebGL2.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/web_env.sh"
OUT="$ROOT/web/dist"
mkdir -p "$OUT"

: "${OPT:=-O0}"

INCLUDES=( -I "$ROOT/engine" -I "$ROOT/web/thirdparty/spdlog/include" )

mapfile -t IO_SOURCES < <(find "$ROOT/engine/Poseidon/IO" -name '*.cpp' \
  ! -name '*_win.cpp' ! -name 'FileOverlapped.cpp' ! -name 'QStreamExt.cpp' ! -name 'ParamFileUsePreprocC.cpp')

SOURCES=(
  "$ROOT/web/src/terrain_bridge.cpp"
  "$ROOT/web/src/data_bridge.cpp"            # listPbo
  "$ROOT/web/src/evaluator_runtime_web.cpp"

  "$ROOT/engine/Poseidon/World/Terrain/WrpReader.cpp"

  # PAA decoder (surface textures)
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

# Extra engine sources appended as the linker reports them.
EXTRA_SOURCES=(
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
  -sEXPORT_NAME=PoseidonTerrain
  -sENVIRONMENT=web,node
  -sALLOW_MEMORY_GROWTH=1
  -sFORCE_FILESYSTEM=1
  -sSTACK_SIZE=8388608
  -sEXPORTED_RUNTIME_METHODS=['FS','ccall']
  -Wl,--error-limit=0
)

echo "== Compiling terrain proof (${#SOURCES[@]} core + ${#EXTRA_SOURCES[@]} extra; IO: ${#IO_SOURCES[@]}) =="
em++ "${CXXFLAGS[@]}" "${SOURCES[@]}" "${EXTRA_SOURCES[@]}" "${LINKFLAGS[@]}" \
  -o "$OUT/poseidon_terrain.js"

echo "== Built: $OUT/poseidon_terrain.{js,wasm} =="
ls -la "$OUT"/poseidon_terrain.*
