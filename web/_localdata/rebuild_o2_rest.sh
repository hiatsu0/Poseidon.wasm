#!/usr/bin/env bash
# Recompile everything NOT covered by build_engine_lib.sh at -O2:
#   gl33 backend, glad, renderdoc stub, the game app, the OpenAL audio backend,
#   and the Evaluator(SQF)+Random engine objects (which live outside engine/Poseidon).
# Run from repo root after `source web_env.sh`.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
BE=web/build-engine
NPROC="${NPROC:-$(nproc 2>/dev/null || echo 12)}"
FAIL=web/build-engine/rebuild_fail.log; : > "$FAIL"

PCH=engine/Poseidon/Foundation/PoseidonPCH.hpp
COMMON=(-std=c++20 -O2 -c -DHAS_CLOCK_GETTIME -Wno-everything -include "$PCH"
  -I web/thirdparty/spdlog/include -I web/thirdparty/inc -I web/thirdparty/inc/opus
  -I thirdparty -I thirdparty/glad/include)
GL=(--use-port=sdl3 -sFULL_ES3 -I engine -I engine/PoseidonGL33)
APP=(--use-port=sdl3 -sFULL_ES3 -I engine -I engine/PoseidonGL33 -I apps/cwr/Game -I apps/cwr/GameBase -I apps/cwr/GameDemo)
ENG=(--use-port=vorbis --use-port=ogg --use-port=freetype --use-port=zlib -I engine -I engine/PoseidonFormats)

run() { # run <outfile> <compiler...> <src>
  local out="$1"; shift
  "$@" -o "$out" 2>>"$FAIL" || echo "FAIL $out" >> "$FAIL"
}
throttle() { while [ "$(jobs -r | wc -l)" -ge "$NPROC" ]; do wait -n; done; }

echo "rebuilding gl33 + app + Evaluator/Random at -O2 (${NPROC}-way)..."

# gl33 C++ backend
for f in engine/PoseidonGL33/*.cpp; do
  run "$BE/gl33/$(basename "$f").o" em++ "${COMMON[@]}" "${GL[@]}" "$f" & throttle
done
# glad (C) + renderdoc web stub
run "$BE/gl33/glad.o" emcc -O2 -c -DHAS_CLOCK_GETTIME -I thirdparty/glad/include thirdparty/glad/src/gl.c & throttle
run "$BE/gl33/renderdoc_stub_web.o" em++ "${COMMON[@]}" "${GL[@]}" web/src/renderdoc_stub_web.cpp & throttle

# app: game client
for f in apps/cwr/GameBase/GameBase.cpp apps/cwr/Game/GameApplication.cpp apps/cwr/GameDemo/GameDemoApplication.cpp; do
  run "$BE/app/$(basename "$f").o" em++ "${COMMON[@]}" "${APP[@]}" "$f" & throttle
done
run "$BE/app/game_main_web.cpp.o" em++ "${COMMON[@]}" "${APP[@]}" web/src/game_main_web.cpp & throttle
run "$BE/app/game_stubs_web.o" em++ "${COMMON[@]}" "${APP[@]}" web/src/game_stubs_web.cpp & throttle
# app: OpenAL audio backend (engine flags + our vendored AL/efx.h in web/thirdparty/inc)
for f in engine/PoseidonOpenAL/SoundSystemOAL.cpp engine/PoseidonOpenAL/WaveOAL.cpp; do
  run "$BE/app/$(basename "$f").o" em++ "${COMMON[@]}" "${ENG[@]}" "$f" & throttle
done

# Evaluator (SQF) + Random engine objects -> obj/ (re-archived below). Skip
# EvaluatorRuntimeStubs.cpp (desktop-only; web uses its own runtime stubs).
for f in engine/Evaluator/EvalState.cpp engine/Evaluator/EvaluatorHost.cpp \
         engine/Evaluator/EvaluatorRuntimeAnchor.cpp engine/Evaluator/MockObjects.cpp \
         engine/Evaluator/SqsRunner.cpp engine/Evaluator/Validate.cpp engine/Evaluator/express.cpp \
         engine/Random/randomGen.cpp; do
  o="$BE/obj/$(echo "$f" | tr '/' '_').o"
  run "$o" em++ "${COMMON[@]}" "${ENG[@]}" "$f" & throttle
done
wait

if grep -q FAIL "$FAIL"; then echo "=== COMPILE FAILURES ==="; cat "$FAIL"; exit 1; fi
echo "all -O2 recompiles OK"

# Re-archive the updated Evaluator/Random objects into the engine lib.
cd "$BE"
ls obj/*.o > objlist.txt
emar rcs libPoseidonWeb.a @objlist.txt
echo "re-archived ($(du -h libPoseidonWeb.a | cut -f1))"
