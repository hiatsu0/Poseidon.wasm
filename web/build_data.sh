#!/usr/bin/env bash
# Build the Poseidon data layer (PBO reader + rapified CONFIG.BIN/ParamFile parser)
# to WebAssembly (Phase 1.5 web-port proof). Reads real Arma: Cold War Assault
# demo data from Emscripten's in-memory filesystem.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/web_env.sh"
OUT="$ROOT/web/dist"
mkdir -p "$OUT"

: "${OPT:=-O0}"

INCLUDES=( -I "$ROOT/engine" -I "$ROOT/web/thirdparty/spdlog/include" )

# Whole IO layer except: Windows-only, Win32-OVERLAPPED, SDL clipboard glue, and
# the non-default preproc backend (keep ParamFileUsePreprocDefault only).
mapfile -t IO_SOURCES < <(find "$ROOT/engine/Poseidon/IO" -name '*.cpp' \
  ! -name '*_win.cpp' \
  ! -name 'FileOverlapped.cpp' \
  ! -name 'QStreamExt.cpp' \
  ! -name 'ParamFileUsePreprocC.cpp')

SOURCES=(
  "$ROOT/web/src/data_bridge.cpp"
  "$ROOT/web/src/evaluator_runtime_web.cpp"

  # SQF evaluator — ParamFile's eval/variable machinery depends on it
  "$ROOT/engine/Evaluator/express.cpp"
  "$ROOT/engine/Evaluator/EvalState.cpp"
  "$ROOT/engine/Evaluator/EvaluatorHost.cpp"
  "$ROOT/engine/Evaluator/SqsRunner.cpp"
  "$ROOT/engine/Evaluator/Validate.cpp"
  "$ROOT/engine/Evaluator/MockObjects.cpp"
  "$ROOT/engine/Random/randomGen.cpp"

  # Foundation closure (from the evaluator build)
  "$ROOT/engine/Poseidon/Foundation/Framework/AppFrame.cpp"
  "$ROOT/engine/Poseidon/Foundation/Memory/FastAlloc.cpp"
  "$ROOT/engine/Poseidon/Foundation/Common/Platform.cpp"

  "${IO_SOURCES[@]}"
)

# Foundation/Filesystem sources appended here as the linker reports them.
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
  -sEXPORT_NAME=PoseidonData
  -sENVIRONMENT=web,node
  -sALLOW_MEMORY_GROWTH=1
  -sFORCE_FILESYSTEM=1
  -sEXPORTED_RUNTIME_METHODS=['FS','ccall']
  -Wl,--error-limit=0
)

echo "== Compiling ${#SOURCES[@]} core + ${#EXTRA_SOURCES[@]} extra TUs (IO: ${#IO_SOURCES[@]}) =="
em++ "${CXXFLAGS[@]}" "${SOURCES[@]}" "${EXTRA_SOURCES[@]}" "${LINKFLAGS[@]}" \
  -o "$OUT/poseidon_data.js"

echo "== Built: $OUT/poseidon_data.{js,wasm} =="
ls -la "$OUT"/poseidon_data.*
