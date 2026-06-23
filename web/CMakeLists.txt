# Standalone Emscripten build of the Poseidon SQF evaluator -> WebAssembly.
#
# This is the Phase 0/1 web-port target. It deliberately does NOT use the main
# project's CMake graph or vcpkg: it compiles only the SQF interpreter plus the
# minimal Foundation source closure it needs, so the headless script VM can run
# in a browser long before the full engine is portable. See web/README.md.
#
# Configure + build (from repo root, with emsdk active on PATH):
#   emcmake cmake -S web -B web/build -G Ninja
#   cmake --build web/build
#
# Output: web/build/poseidon_evaluator.{js,wasm}; copy/symlink next to index.html
# (or set -DWEB_DIST_DIR=${CMAKE_SOURCE_DIR}/../dist to emit straight into web/dist).

cmake_minimum_required(VERSION 3.25)
project(PoseidonEvaluatorWeb LANGUAGES CXX)

if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "Configure with emcmake: `emcmake cmake -S web -B web/build -G Ninja`")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

# Evaluator core + its minimal Foundation/runtime closure (grown empirically by
# resolving link-time undefined symbols; see web/build_evaluator.sh).
add_executable(poseidon_evaluator
  src/evaluator_bridge.cpp
  src/evaluator_runtime_web.cpp

  ${REPO_ROOT}/engine/Evaluator/express.cpp
  ${REPO_ROOT}/engine/Evaluator/EvalState.cpp
  ${REPO_ROOT}/engine/Evaluator/EvaluatorHost.cpp
  ${REPO_ROOT}/engine/Evaluator/SqsRunner.cpp
  ${REPO_ROOT}/engine/Evaluator/Validate.cpp
  ${REPO_ROOT}/engine/Evaluator/MockObjects.cpp
  ${REPO_ROOT}/engine/Random/randomGen.cpp

  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/AppFrame.cpp   # GlobalTickCount, ErrorMessage
  ${REPO_ROOT}/engine/Poseidon/Foundation/Memory/FastAlloc.cpp     # FastCAlloc pool allocator
  ${REPO_ROOT}/engine/Poseidon/Foundation/Common/Platform.cpp      # strcmpi/stricmp/strnicmp POSIX shims
)

target_include_directories(poseidon_evaluator PRIVATE
  ${REPO_ROOT}/engine
  ${REPO_ROOT}/web/thirdparty/spdlog/include
)

target_compile_definitions(poseidon_evaluator PRIVATE HAS_CLOCK_GETTIME)
target_compile_options(poseidon_evaluator PRIVATE
  -Wno-varargs
  # The engine is always built with this prelude force-included (it is the
  # precompiled header for every native target); replicate that here.
  -include ${REPO_ROOT}/engine/Poseidon/Foundation/PoseidonPCH.hpp
)

target_link_options(poseidon_evaluator PRIVATE
  -lembind
  "-sMODULARIZE=1"
  "-sEXPORT_NAME=PoseidonEvaluator"
  "-sENVIRONMENT=web,node"
  "-sALLOW_MEMORY_GROWTH=1"
)

# ── Phase 1.5: data layer (PBO reader + rapified CONFIG.BIN/ParamFile parser) ──
# Reads real game data from MEMFS. Pulls in the whole IO layer (minus Windows-only,
# Win32-OVERLAPPED, SDL clipboard glue, and the non-default preproc backend).
file(GLOB_RECURSE IO_SOURCES CONFIGURE_DEPENDS ${REPO_ROOT}/engine/Poseidon/IO/*.cpp)
list(FILTER IO_SOURCES EXCLUDE REGEX "_win\\.cpp$")
list(FILTER IO_SOURCES EXCLUDE REGEX "(FileOverlapped|QStreamExt|ParamFileUsePreprocC)\\.cpp$")

add_executable(poseidon_data
  src/data_bridge.cpp
  src/evaluator_runtime_web.cpp

  ${REPO_ROOT}/engine/Evaluator/express.cpp
  ${REPO_ROOT}/engine/Evaluator/EvalState.cpp
  ${REPO_ROOT}/engine/Evaluator/EvaluatorHost.cpp
  ${REPO_ROOT}/engine/Evaluator/SqsRunner.cpp
  ${REPO_ROOT}/engine/Evaluator/Validate.cpp
  ${REPO_ROOT}/engine/Evaluator/MockObjects.cpp
  ${REPO_ROOT}/engine/Random/randomGen.cpp

  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/AppFrame.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Memory/FastAlloc.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Common/Platform.cpp

  ${IO_SOURCES}
)
target_include_directories(poseidon_data PRIVATE
  ${REPO_ROOT}/engine
  ${REPO_ROOT}/web/thirdparty/spdlog/include)
target_compile_definitions(poseidon_data PRIVATE HAS_CLOCK_GETTIME)
target_compile_options(poseidon_data PRIVATE
  -Wno-varargs
  -include ${REPO_ROOT}/engine/Poseidon/Foundation/PoseidonPCH.hpp)
target_link_options(poseidon_data PRIVATE
  -lembind
  "-sMODULARIZE=1" "-sEXPORT_NAME=PoseidonData"
  "-sENVIRONMENT=web,node" "-sALLOW_MEMORY_GROWTH=1" "-sFORCE_FILESYSTEM=1"
  "SHELL:-sEXPORTED_RUNTIME_METHODS=['FS','ccall']")

# ── Phase 3: texture-pipeline proof (real PAA decoder -> RGBA -> WebGL2) ──
# Same IO closure as poseidon_data, plus the engine's PAA/PAC decoder. Note the
# big stack: the engine's LZW decoder nests two ~4 KB text_buf[] arrays that
# overflow Emscripten's 64 KB default stack on the deep decode call chain.
add_executable(poseidon_texture
  src/texture_bridge.cpp
  src/data_bridge.cpp                       # listPbo (find .paa entries)
  src/evaluator_runtime_web.cpp

  ${REPO_ROOT}/engine/Poseidon/Graphics/Textures/PAADecoder.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/Font/Pactext.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/ColorsP.cpp

  ${REPO_ROOT}/engine/Evaluator/express.cpp
  ${REPO_ROOT}/engine/Evaluator/EvalState.cpp
  ${REPO_ROOT}/engine/Evaluator/EvaluatorHost.cpp
  ${REPO_ROOT}/engine/Evaluator/SqsRunner.cpp
  ${REPO_ROOT}/engine/Evaluator/Validate.cpp
  ${REPO_ROOT}/engine/Evaluator/MockObjects.cpp
  ${REPO_ROOT}/engine/Random/randomGen.cpp

  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/AppFrame.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Memory/FastAlloc.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Common/Platform.cpp

  ${IO_SOURCES}
)
target_include_directories(poseidon_texture PRIVATE
  ${REPO_ROOT}/engine ${REPO_ROOT}/web/thirdparty/spdlog/include)
target_compile_definitions(poseidon_texture PRIVATE HAS_CLOCK_GETTIME)
target_compile_options(poseidon_texture PRIVATE
  -Wno-varargs -include ${REPO_ROOT}/engine/Poseidon/Foundation/PoseidonPCH.hpp)
target_link_options(poseidon_texture PRIVATE
  -lembind "-sMODULARIZE=1" "-sEXPORT_NAME=PoseidonTexture"
  "-sENVIRONMENT=web,node" "-sALLOW_MEMORY_GROWTH=1" "-sFORCE_FILESYSTEM=1"
  "-sSTACK_SIZE=4194304" "SHELL:-sEXPORTED_RUNTIME_METHODS=['FS','ccall']")

# ── Phase 3: P3D model proof (ODOL/MLOD loaders -> LOD mesh -> WebGL2) ──
# Texture closure + the PoseidonFormats C-API. The P3D loaders are header-only;
# geometry needs neither the graphics engine nor the custom heap (GEngine/GApp/
# SetMemorySystemReady/LocalizeString are stubbed in evaluator_runtime_web.cpp).
add_executable(poseidon_model
  src/model_bridge.cpp
  src/data_bridge.cpp                       # listPbo (find .p3d entries)
  src/evaluator_runtime_web.cpp

  ${REPO_ROOT}/engine/PoseidonFormats/PoseidonFormats.cpp
  ${REPO_ROOT}/engine/Poseidon/Asset/Formats/BISBinaryStream.cpp          # decompressLZSS
  ${REPO_ROOT}/engine/Poseidon/Asset/Formats/Common/FormatDetector.cpp    # DetectFormat
  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/PoTime.cpp            # getSystemTime

  ${REPO_ROOT}/engine/Poseidon/Graphics/Textures/PAADecoder.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/Font/Pactext.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/ColorsP.cpp

  ${REPO_ROOT}/engine/Evaluator/express.cpp
  ${REPO_ROOT}/engine/Evaluator/EvalState.cpp
  ${REPO_ROOT}/engine/Evaluator/EvaluatorHost.cpp
  ${REPO_ROOT}/engine/Evaluator/SqsRunner.cpp
  ${REPO_ROOT}/engine/Evaluator/Validate.cpp
  ${REPO_ROOT}/engine/Evaluator/MockObjects.cpp
  ${REPO_ROOT}/engine/Random/randomGen.cpp

  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/AppFrame.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Memory/FastAlloc.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Common/Platform.cpp

  ${IO_SOURCES}
)
target_include_directories(poseidon_model PRIVATE
  ${REPO_ROOT}/engine ${REPO_ROOT}/engine/PoseidonFormats ${REPO_ROOT}/web/thirdparty/spdlog/include)
target_compile_definitions(poseidon_model PRIVATE HAS_CLOCK_GETTIME)
target_compile_options(poseidon_model PRIVATE
  -Wno-varargs -Wno-c++11-narrowing
  -include ${REPO_ROOT}/engine/Poseidon/Foundation/PoseidonPCH.hpp)
target_link_options(poseidon_model PRIVATE
  -lembind "-sMODULARIZE=1" "-sEXPORT_NAME=PoseidonModel"
  "-sENVIRONMENT=web,node" "-sALLOW_MEMORY_GROWTH=1" "-sFORCE_FILESYSTEM=1"
  "-sSTACK_SIZE=8388608" "SHELL:-sEXPORTED_RUNTIME_METHODS=['FS','ccall']")

# ── Populated world (WRP terrain + object placements + P3D models + PAA) ──
# One module so terrain, models and textures share a single MEMFS.
add_executable(poseidon_world
  src/world_bridge.cpp
  src/evaluator_runtime_web.cpp

  ${REPO_ROOT}/engine/Poseidon/World/Terrain/WrpReader.cpp
  ${REPO_ROOT}/engine/PoseidonFormats/PoseidonFormats.cpp
  ${REPO_ROOT}/engine/Poseidon/Asset/Formats/BISBinaryStream.cpp
  ${REPO_ROOT}/engine/Poseidon/Asset/Formats/Common/FormatDetector.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/PoTime.cpp

  ${REPO_ROOT}/engine/Poseidon/Graphics/Textures/PAADecoder.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/Font/Pactext.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/ColorsP.cpp

  ${REPO_ROOT}/engine/Evaluator/express.cpp
  ${REPO_ROOT}/engine/Evaluator/EvalState.cpp
  ${REPO_ROOT}/engine/Evaluator/EvaluatorHost.cpp
  ${REPO_ROOT}/engine/Evaluator/SqsRunner.cpp
  ${REPO_ROOT}/engine/Evaluator/Validate.cpp
  ${REPO_ROOT}/engine/Evaluator/MockObjects.cpp
  ${REPO_ROOT}/engine/Random/randomGen.cpp

  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/AppFrame.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Memory/FastAlloc.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Common/Platform.cpp

  ${IO_SOURCES}
)
target_include_directories(poseidon_world PRIVATE
  ${REPO_ROOT}/engine ${REPO_ROOT}/engine/PoseidonFormats ${REPO_ROOT}/web/thirdparty/spdlog/include)
target_compile_definitions(poseidon_world PRIVATE HAS_CLOCK_GETTIME)
target_compile_options(poseidon_world PRIVATE
  -Wno-varargs -Wno-c++11-narrowing
  -include ${REPO_ROOT}/engine/Poseidon/Foundation/PoseidonPCH.hpp)
target_link_options(poseidon_world PRIVATE
  -lembind "-sMODULARIZE=1" "-sEXPORT_NAME=PoseidonWorld"
  "-sENVIRONMENT=web,node" "-sALLOW_MEMORY_GROWTH=1" "-sFORCE_FILESYSTEM=1"
  "-sSTACK_SIZE=8388608" "SHELL:-sEXPORTED_RUNTIME_METHODS=['FS','ccall']")

# ── Terrain proof (WRP world reader -> heightmap -> WebGL2) ──
# Texture closure + the engine's WrpReader (its deps are all already in the IO
# closure, so this adds a single source file).
add_executable(poseidon_terrain
  src/terrain_bridge.cpp
  src/data_bridge.cpp
  src/evaluator_runtime_web.cpp

  ${REPO_ROOT}/engine/Poseidon/World/Terrain/WrpReader.cpp

  ${REPO_ROOT}/engine/Poseidon/Graphics/Textures/PAADecoder.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/Font/Pactext.cpp
  ${REPO_ROOT}/engine/Poseidon/Graphics/Rendering/ColorsP.cpp

  ${REPO_ROOT}/engine/Evaluator/express.cpp
  ${REPO_ROOT}/engine/Evaluator/EvalState.cpp
  ${REPO_ROOT}/engine/Evaluator/EvaluatorHost.cpp
  ${REPO_ROOT}/engine/Evaluator/SqsRunner.cpp
  ${REPO_ROOT}/engine/Evaluator/Validate.cpp
  ${REPO_ROOT}/engine/Evaluator/MockObjects.cpp
  ${REPO_ROOT}/engine/Random/randomGen.cpp

  ${REPO_ROOT}/engine/Poseidon/Foundation/Framework/AppFrame.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Memory/FastAlloc.cpp
  ${REPO_ROOT}/engine/Poseidon/Foundation/Common/Platform.cpp

  ${IO_SOURCES}
)
target_include_directories(poseidon_terrain PRIVATE
  ${REPO_ROOT}/engine ${REPO_ROOT}/web/thirdparty/spdlog/include)
target_compile_definitions(poseidon_terrain PRIVATE HAS_CLOCK_GETTIME)
target_compile_options(poseidon_terrain PRIVATE
  -Wno-varargs -Wno-c++11-narrowing
  -include ${REPO_ROOT}/engine/Poseidon/Foundation/PoseidonPCH.hpp)
target_link_options(poseidon_terrain PRIVATE
  -lembind "-sMODULARIZE=1" "-sEXPORT_NAME=PoseidonTerrain"
  "-sENVIRONMENT=web,node" "-sALLOW_MEMORY_GROWTH=1" "-sFORCE_FILESYSTEM=1"
  "-sSTACK_SIZE=8388608" "SHELL:-sEXPORTED_RUNTIME_METHODS=['FS','ccall']")

# ── Phase 2: cooperative main-loop scaffold (SDL3 + WebGL2 + set_main_loop) ──
# Standalone app (has main()); not modularized — auto-runs on a <canvas>.
add_executable(loop src/loop_scaffold.cpp)
set_target_properties(loop PROPERTIES SUFFIX ".js")
target_compile_options(loop PRIVATE "SHELL:--use-port=sdl3" -sFULL_ES3)
target_link_options(loop PRIVATE
  "SHELL:--use-port=sdl3"
  -sFULL_ES3 "-sMIN_WEBGL_VERSION=2" "-sMAX_WEBGL_VERSION=2"
  "-sALLOW_MEMORY_GROWTH=1" "-sENVIRONMENT=web")

# Emit the .js (+ .wasm) targets. Optionally drop straight into web/dist.
set(WEB_DIST_DIR "" CACHE PATH "If set, also copy artifacts here (e.g. web/dist)")
if(WEB_DIST_DIR)
  foreach(t poseidon_evaluator poseidon_data poseidon_texture poseidon_model poseidon_terrain poseidon_world loop)
    add_custom_command(TARGET ${t} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory ${WEB_DIST_DIR}
      COMMAND ${CMAKE_COMMAND} -E copy
        $<TARGET_FILE_DIR:${t}>/${t}.js
        $<TARGET_FILE_DIR:${t}>/${t}.wasm
        ${WEB_DIST_DIR}/
      COMMENT "Copying ${t} WASM artifacts to ${WEB_DIST_DIR}")
  endforeach()
endif()
