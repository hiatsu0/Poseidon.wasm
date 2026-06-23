#!/usr/bin/env bash
# Stage 2: compile the whole Poseidon engine to WASM object code and archive it
# into a static library (libPoseidonWeb.a). Surfaces codegen-time issues the
# syntax-only survey missed, and is the input to the app-link step.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/web_env.sh"
cd "$ROOT"
OBJ="$ROOT/web/build-engine/obj"; mkdir -p "$OBJ"
LIB="$ROOT/web/build-engine/libPoseidonWeb.a"
FAILLOG="$ROOT/web/build-engine/fail.log"; : > "$FAILLOG"

: "${OPT:=-O0}"

# Excluded: Win32/x86 files with in-tree POSIX alternates, files needing a source
# change, and browser-excluded subsystems (see WEB_PORT_PLAN §6b).
# ParamFileUsePreprocDefault.cpp is the NO-OP preprocessor selector; the web build
# uses the real C preprocessor (ParamFileUsePreprocC.cpp) instead. Both define
# ParamFile::_defaultPreprocFunctions, so building both = duplicate symbol. Exclude
# the Default one so only PreprocC is archived (text .cpp configs must preprocess).
EXCLUDE='Dev/Debug/DebugWin.cpp|Graphics/Shared/RenderDocCapture.cpp|Foundation/Memory/JimboAllocator.cpp|Foundation/Memory/MemTable.cpp|Foundation/Memory/MemGrow.cpp|Foundation/Platform/TickCountWin32.cpp|Foundation/Math/V3QuadsP3.cpp|Foundation/Threads/PoCritical.cpp|Foundation/Platform/CrashHandler.cpp|Network/MasterServerServiceClient.cpp|IO/ParamFile/ParamFileUsePreprocDefault.cpp'

FLAGS=(-std=c++20 "$OPT" -c -DHAS_CLOCK_GETTIME -Wno-everything
  --use-port=vorbis --use-port=ogg --use-port=freetype --use-port=zlib
  -include "$ROOT/engine/Poseidon/Foundation/PoseidonPCH.hpp"
  -I "$ROOT/engine" -I "$ROOT/engine/PoseidonFormats"
  -I "$ROOT/web/thirdparty/spdlog/include" -I "$ROOT/web/thirdparty/inc"
  -I "$ROOT/web/thirdparty/inc/opus" -I "$ROOT/thirdparty" -I "$ROOT/thirdparty/glad/include")

mapfile -t FILES < <(find engine/Poseidon -name '*.cpp' ! -name '*_win.cpp' | grep -vE "$EXCLUDE")
total=${#FILES[@]}; i=0
NPROC="${NPROC:-$(nproc 2>/dev/null || echo 8)}"
echo "compiling $total files at ${OPT} with ${NPROC}-way parallelism..."
for f in "${FILES[@]}"; do
  i=$((i+1))
  o="$OBJ/$(echo "$f" | tr '/' '_').o"
  { em++ "${FLAGS[@]}" "$f" -o "$o" 2>>"$FAILLOG" || echo "OBJFAIL $f" >> "$FAILLOG"; } &
  while [ "$(jobs -r | wc -l)" -ge "$NPROC" ]; do wait -n; done
  [ $((i % 100)) -eq 0 ] && echo "  launched $i/$total"
done
wait
bad=$(grep -c OBJFAIL "$FAILLOG" 2>/dev/null) || true; bad=${bad:-0}; ok=$((total - bad))
echo "=== compiled ok=$ok bad=$bad of $total ==="
echo "archiving $ok objects -> libPoseidonWeb.a"
emar rcs "$LIB" "$OBJ"/*.o
ls -la "$LIB"
echo "=== archive done. size: $(du -h "$LIB" | cut -f1) ==="
