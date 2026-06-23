#!/usr/bin/env bash
# Build the Poseidon SQF evaluator to WebAssembly (Phase 1 web-port proof).
#
# Standalone em++ build of the evaluator core + the minimal Foundation source
# closure it needs. Deliberately bypasses the project's vcpkg/CMake graph so the
# headless interpreter can run in a browser before the full engine is portable.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"   # repo root (CWR/)
source "$ROOT/web_env.sh"

OUT="$ROOT/web/dist"
mkdir -p "$OUT"

INCLUDES=(
  -I "$ROOT/engine"
  -I "$ROOT/web/thirdparty/spdlog/include"
)

# Evaluator core + its required Foundation/runtime source closure.
# Grown empirically by resolving undefined symbols at link time.
SOURCES=(
  "$ROOT/web/src/evaluator_bridge.cpp"
  "$ROOT/web/src/evaluator_runtime_web.cpp"   # default mem/appframe globals

  # SQF/SQS interpreter
  "$ROOT/engine/Evaluator/express.cpp"
  "$ROOT/engine/Evaluator/EvalState.cpp"
  "$ROOT/engine/Evaluator/EvaluatorHost.cpp"
  "$ROOT/engine/Evaluator/SqsRunner.cpp"
  "$ROOT/engine/Evaluator/Validate.cpp"
  "$ROOT/engine/Evaluator/MockObjects.cpp"

  # PRNG used by express.cpp
  "$ROOT/engine/Random/randomGen.cpp"
)

# Extra Foundation sources appended here as the linker reports them.
FOUNDATION_SOURCES=(
  "$ROOT/engine/Poseidon/Foundation/Framework/AppFrame.cpp"   # GlobalTickCount, ErrorMessage
  "$ROOT/engine/Poseidon/Foundation/Memory/FastAlloc.cpp"     # FastCAlloc pool allocator
  "$ROOT/engine/Poseidon/Foundation/Common/Platform.cpp"      # strcmpi/stricmp/strnicmp POSIX shims
)

: "${OPT:=-O0}"   # override with OPT=-O2 for the release build

CXXFLAGS=(
  -std=c++20
  "$OPT"
  -DHAS_CLOCK_GETTIME
  -Wno-varargs
  # The engine is always compiled with this prelude force-included (it's the
  # precompiled header for every target), so replicate that here.
  -include "$ROOT/engine/Poseidon/Foundation/PoseidonPCH.hpp"
  "${INCLUDES[@]}"
)

LINKFLAGS=(
  -lembind
  -sMODULARIZE=1
  -sEXPORT_NAME=PoseidonEvaluator
  -sENVIRONMENT=web,node
  -sALLOW_MEMORY_GROWTH=1
  -Wl,--error-limit=0
  -sEXPORTED_RUNTIME_METHODS=['ccall','cwrap']
)

echo "== Compiling ${#SOURCES[@]} core + ${#FOUNDATION_SOURCES[@]} foundation TUs =="
em++ "${CXXFLAGS[@]}" "${SOURCES[@]}" "${FOUNDATION_SOURCES[@]}" \
  "${LINKFLAGS[@]}" \
  -o "$OUT/poseidon_evaluator.js"

echo "== Built: $OUT/poseidon_evaluator.{js,wasm} =="
ls -la "$OUT"
