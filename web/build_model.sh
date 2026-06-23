#!/usr/bin/env bash
# Build the P3D model proof to WebAssembly: the engine's ODOL/MLOD P3D loaders
# (via the PoseidonFormats C-API) extracting a real model's LOD mesh, for WebGL2.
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
  "$ROOT/web/src/model_bridge.cpp"
  "$ROOT/web/src/data_bridge.cpp"            # listPbo (find .p3d entries)
  "$ROOT/web/src/evaluator_runtime_web.cpp"

  "$ROOT/engine/PoseidonFormats/PoseidonFormats.cpp"

  # PAA decoder (materials/textures) + container parser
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

# Extra engine sources (model/loader/graphics) appended as the linker reports them.
EXTRA_SOURCES=(
  "$ROOT/engine/Poseidon/Asset/Formats/BISBinaryStream.cpp"          # BinaryReader::decompressLZSS
  "$ROOT/engine/Poseidon/Asset/Formats/Common/FormatDetector.cpp"    # P3DFormatDetector::DetectFormat
  "$ROOT/engine/Poseidon/Foundation/Framework/PoTime.cpp"            # getSystemTime
  # Geometry loading needs neither the graphics engine nor the custom heap:
  #   - GEngine/GApp (null) + SetMemorySystemReady + LocalizeString are stubbed in
  #     evaluator_runtime_web.cpp, so EngineDummy.cpp/Engine.cpp (which drag in
  #     font/text/SDL-input) and the Windows-coupled MemTable.cpp are NOT built.
)

CXXFLAGS=(
  -std=c++20 "$OPT"
  -DHAS_CLOCK_GETTIME
  -Wno-varargs
  -Wno-c++11-narrowing   # timeval{tv_usec} narrowing: suseconds_t is int on Emscripten, long on Linux
  -include "$ROOT/engine/Poseidon/Foundation/PoseidonPCH.hpp"
  "${INCLUDES[@]}"
)

LINKFLAGS=(
  -lembind
  -sMODULARIZE=1
  -sEXPORT_NAME=PoseidonModel
  -sENVIRONMENT=web,node
  -sALLOW_MEMORY_GROWTH=1
  -sFORCE_FILESYSTEM=1
  -sSTACK_SIZE=8388608         # P3D loaders + PAA LZW are stack-heavy
  -sEXPORTED_RUNTIME_METHODS=['FS','ccall']
  -Wl,--error-limit=0
)

echo "== Compiling P3D model proof (${#SOURCES[@]} core + ${#EXTRA_SOURCES[@]} extra; IO: ${#IO_SOURCES[@]}) =="
em++ "${CXXFLAGS[@]}" "${SOURCES[@]}" "${EXTRA_SOURCES[@]}" "${LINKFLAGS[@]}" \
  -o "$OUT/poseidon_model.js"

echo "== Built: $OUT/poseidon_model.{js,wasm} =="
ls -la "$OUT"/poseidon_model.*
