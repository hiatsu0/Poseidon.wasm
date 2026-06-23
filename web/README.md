# Poseidon → Web (experimental WebAssembly port)

Work-in-progress effort to run the Bohemia Interactive **CWR** engine (Arma: Cold
War Assault / Operation Flashpoint, the "Poseidon" engine) in a web browser by
compiling the existing C++ to WebAssembly with **Emscripten**. See
[`../WEB_PORT_PLAN.md`](../WEB_PORT_PLAN.md) for the full strategy and roadmap.

> Unofficial and experimental. Not affiliated with or endorsed by Bohemia
> Interactive; not an "Arma" product. Engine code is GPL-3.0. No game data here.

## Status

### Phase 1 — SQF interpreter in the browser ✅

The original **SQF/SQS script interpreter** compiles to WASM and evaluates
expressions in the browser (and Node). Headless-core proof: pure compute, no
graphics/IO/threads. Page: `index.html`. The entire source closure is the
interpreter plus **three** Foundation `.cpp` files.

```sh
sin 30                              => 0.5     # ARMA scripting works in degrees
1 + 2 * 3                           => 7
format ["%1 squared is %2", 9, 81]  => "9 squared is 81"
count [1,2,3,4,5,6]                 => 6
if (3 > 2) then {"a"} else {"b"}    => "a"
```

### Phase 1.5 — reading real game data in the browser ✅

The engine's **data layer** — rapified `CONFIG.BIN`/ParamFile config parser and
`.pbo` archive reader — compiles to WASM and reads the **actual demo data**.
Files are delivered into Emscripten's in-memory filesystem (MEMFS) and read
through the engine's normal POSIX file path; `mmap` works on MEMFS (whole-file,
offset 0), with a loaded-buffer fallback. Page: `data.html` (file picker — your
files stay local). Verified against the CWA Remastered Demo:

- `BIN/CONFIG.BIN` → parsed **51 top-level config classes** (`CfgVehicles`,
  `CfgWeapons`, `CfgAmmo`, `CfgModels`, `CfgSounds`, …), re-serialized to 706 KB
  of OFP config text.
- `DTA/Misc.pbo` → opened the archive and listed its **46 entries**
  (`.paa`/`.pac` textures, `.p3d` models) with sizes.

Source closure: the SQF interpreter (ParamFile's eval machinery needs it) + the
same three Foundation files + the whole `engine/Poseidon/IO` layer, minus the
Windows-only files, the Win32-OVERLAPPED path, the SDL clipboard glue
(`QStreamExt.cpp`), and the non-default preproc backend.

> Note: at `-O0` the binary-config parse logs one non-fatal debug assertion
> (`ParamFile.cpp:2212 n==0`); the parse still completes fully. Disabled in
> optimized (`-O2`) builds.

### Phase 2 — cooperative main loop in the browser ✅

The #1 port blocker is the engine's **blocking** `while (!m_closeRequest) { AppIdle();
HandleEvents(); }` loop (`GameApplication::RunMainLoop`), which never yields to the
browser. `web/src/loop_scaffold.cpp` is the inverted shape: an
`emscripten_set_main_loop` callback built with the engine's actual windowing lib
(**SDL3**, Emscripten port) and a **WebGL2** (GLES3) context. Page: `loop.html`.
Verified in headless Chrome (CDP, real-time):

- `phase=GAMEPLAY frame=… fps=60` — the loop runs at 60 fps, **yielding to the
  browser each frame** (RAF-driven).
- Context reports `WebGL 2.0 (OpenGL ES 3.0)`; a GLSL **ES 3.00** spinning triangle
  renders to the canvas (the shader target Phase 3 ports the engine's `#version 330`
  shaders to).
- Faithful to the engine frame structure: SDL event pump → clamped `deltaT`
  (`saturateMin(deltaT, 0.3)`) → 50 Hz fixed-timestep accumulator → render + swap,
  with the frame-pacing `Sleep()`s removed.
- The nested startup pump (`while (ProgressScript) I_AM_ALIVE()`) is modeled as a
  `BOOT`→`GAMEPLAY` transition inside the one cooperative loop.

This is the harness the real `RunMainLoop` callback plugs into; it is **not** the
engine renderer yet (Phase 3). The concrete source-level refactor of `RunMainLoop`
is written up in [`PHASE2_MAINLOOP.md`](PHASE2_MAINLOOP.md).

### Phase 3 (start) — real OFP textures in WebGL2 ✅

The biggest HIGH-severity graphics blocker is the PAA/S3TC texture path. This
proves it end-to-end: the engine's **actual** PAA/PAC decoder
(`Graphics/Textures/PAADecoder` — DXT1/3/5 + ARGB/AI88 → RGBA8888) compiled to
WASM, fed a real texture pulled from a demo `.pbo` with the engine's own bank
reader, then uploaded to a **WebGL2** texture and drawn with a GLSL **ES 3.00**
shader. Page: `texture.html` (file picker). Verified in headless Chrome: the
demo's `usa.paa` (the US-side image) decodes 128×128 and renders correctly on the
transparency checkerboard.

Decode runs in WASM; the GL upload is plain `RGBA8` (no GPU S3TC dependency —
sidesteps the `WEBGL_compressed_texture_s3tc` availability problem by decoding on
the CPU). The `#version 300 es` shader is the WebGL2 target Phase 3 ports the
engine's `#version 330` shaders to.

> **Gotcha found (documented for the wider port):** the engine's PAA LZW decoder
> (`Pactext.cpp` `LoadPaaBin16` + `DecodeLZW`) nests two ~4 KB `text_buf[]` stack
> arrays. Emscripten's **64 KB default stack** overflows on the deep decode call
> chain — a hard `memory access out of bounds` trap with no SAFE_HEAP message.
> Fixed with `-sSTACK_SIZE=4194304`. Expect to need a larger stack across the
> engine port wherever recursive/buffer-heavy native code runs.

### Phase 3 (cont.) — real OFP 3D models in WebGL2 ✅

The engine's **actual ODOL/MLOD P3D loaders** (via the `PoseidonFormats` C-API —
the same geometry-extraction surface that backs the Blender addon) compiled to
WASM, fed a real `.p3d` pulled from a demo `.pbo` with the engine's bank reader.
The bridge returns a triangulated LOD mesh (positions / normals / UVs / indices +
per-material texture names) as zero-copy views; JS uploads them to WebGL2 buffers
and renders with a perspective orbit camera and a GLSL **ES 3.00** shader. Page:
`model.html` (file picker; demo button loads the UH-60 from `Data3D.pbo`).
Verified in headless Chrome: the demo `uh-60.p3d` (UH-60 Black Hawk) loads its
highest-detail visual LOD (2,472 tris of 17 LODs) and renders as a recognizable
helicopter; `jeep.p3d` likewise.

**Textured** (this is the full asset pipeline end-to-end): the bridge also resolves
each material's texture across PBOs (`decodeTextureFromPbo`) and decodes it to RGBA
in WASM; the viewer uploads one WebGL2 texture per material, splits the mesh into
per-material draw groups, and samples with the model's UVs. The demo UH-60 renders
with its olive-drab military camouflage (65/66 materials textured); the jeep
likewise (34/35). Textures resolve from **Data.pbo** (OFP convention: Data.pbo =
textures, Data3D.pbo = models), so the demo fetches both.

Details worth noting:
- **Closure surprise:** the loaders are header-only and geometry needs **neither
  the graphics engine nor the custom heap**. `GEngine`/`GApp` (null),
  `SetMemorySystemReady`, and `LocalizeString` are stubbed in
  `evaluator_runtime_web.cpp`, so `EngineDummy.cpp`/`Engine.cpp` (font/text/SDL
  input) and the Windows-coupled `MemTable.cpp` are **not** built. Total extra
  engine sources beyond the texture closure: **3**.
- **`.pac` vs `.paa`:** `.pac` is the older *paletted* format — it must decode via
  the PAC path (`DecodePAABuffer(..., isPaa=false)`), or `LoadPaaBin16` mis-parses
  it (garbage / LZW errors). Most OFP vehicle textures are `.pac`.
- **Alpha faces:** OFP rotors and glass are flat quads with an alpha texture.
  Untextured + opaque, the main rotor disc covers the whole helicopter. The viewer
  classifies those faces by material name (`rotor`, `sklo`=glass, `vrtul`, …) using
  the bridge's per-triangle material indices and draws them blended (using the
  texture's own alpha) in a second pass — so the body shows through.
- A `suseconds_t` narrowing in `PoTime.cpp` (`int` on Emscripten vs `long` on
  Linux) needs `-Wno-c++11-narrowing`.

### Terrain — the OFP island in WebGL2 ✅

The engine's own **WRP world reader** (`World/Terrain/WrpReader` — OPRW/RVW)
compiled to WASM, fed the demo island's standalone `demo.wrp`. Page: `terrain.html`
(file picker; demo button loads the island). Verified in headless Chrome: it reads
**OPRW v2, a 256×256 heightmap (65,536 cells, −100…521 m), 190 surface textures,
and 103,114 object placements** — the real **Abel** island. JS builds a
triangulated grid (130k tris) from the heightmap, derives normals from the height
gradient, shades by elevation + slope (sea → beach → grass → forest → rock → snow)
with a sun light and a translucent sea plane — a recognizable 3D island with
coastlines, bays and a snow-capped peak.

`WrpReader.cpp` added **zero** extra closure (all its deps — `QBStream`,
`SerializeBin`, `Math3D`, `RString` — were already in the IO/Foundation closure).

### Populated world — terrain + 100k objects in WebGL2 ✅

Everything together. A single **`poseidon_world`** module (so terrain, models and
textures share one MEMFS) combines the WRP reader, the ODOL P3D loader and the PAA
decoder. Page: `world.html`. Verified in headless Chrome: it reads the island
heightmap **and** the **103,114 object placements** (248 classes — mostly OFP
vegetation: `str borovice`=pine, `ker`=bush, `krovi`=shrub), groups them by class,
loads each model's lowest visual LOD + texture from the demo PBOs, and draws one
`drawElementsInstanced` per class with a per-instance transform matrix
(alpha-cutout foliage). **101,298 of 103,114 objects placed across the top 60
classes** — a recognizable forested OFP island: trees clustering in the lowlands,
thinning toward the snow-capped peak.

- The WRP gives each object a class name (a `.p3d` path → entry in `Data3D.pbo`)
  and a `Matrix4` transform; the bridge packs all transforms into one Float32 view
  (`objMatrixView`, objects×16) + a per-object class index (`objNameIdxView`).
- **Memory-growth gotcha:** with `-sALLOW_MEMORY_GROWTH`, a `typed_memory_view` is
  detached the moment WASM memory grows. The viewer must **copy** long-lived views
  (object matrices, heightmap) to plain JS arrays *before* loading models/textures
  (which allocate and may grow memory), or reads throw "detached ArrayBuffer".

## Layout

| Path | What |
| --- | --- |
| `src/evaluator_bridge.cpp` | embind bridge exposing `evalSqf` / `evalSqs` to JS |
| `src/data_bridge.cpp` | embind bridge exposing `parseConfigBin` / `listPbo` to JS |
| `src/evaluator_runtime_web.cpp` | default mem/app-frame globals (replaces the engine's native runtime, bypassing mimalloc) |
| `src/loop_scaffold.cpp` | Phase 2 cooperative main loop (SDL3 + WebGL2 + `emscripten_set_main_loop`) |
| `src/texture_bridge.cpp` | Phase 3 PAA decode bridge (`decodePaaFromPbo` / `decodePaaFile` / `texView`) |
| `src/model_bridge.cpp` | P3D mesh bridge (`loadP3DFromPbo` / `selectLod` / mesh views / `decodeTextureFromPbo` / `texRgbaView`) |
| `index.html` | SQF REPL page |
| `data.html` | game-data page (parse CONFIG.BIN, list PBOs) |
| `loop.html` | cooperative main-loop demo (boots, then a WebGL2 gameplay loop) |
| `src/terrain_bridge.cpp` | WRP terrain bridge (`loadWrp` / `heightView` / `texIndexView` / `decodeSurfaceTexture`) |
| `texture.html` | real OFP textures decoded in WASM, rendered in WebGL2 |
| `model.html` | real OFP 3D models loaded in WASM, rendered in WebGL2 (orbit camera) |
| `terrain.html` | the real OFP island heightmap read in WASM, rendered in WebGL2 |
| `src/world_bridge.cpp` | unified WRP terrain + objects + P3D + PAA bridge (one module) |
| `world.html` | the populated island — terrain + 100k instanced objects in WebGL2 |
| `build_*.sh` (`evaluator`/`data`/`loop`/`texture`/`model`/`terrain`/`world`) | direct `em++` builds (fast iteration) |
| `CMakeLists.txt` | equivalent `emcmake` CMake build (all targets) |
| `PHASE2_MAINLOOP.md` | the concrete `RunMainLoop` → `set_main_loop` refactor design |
| `thirdparty/spdlog` | vendored header-only logging dep (the one external include the Foundation layer needs) |
| `dist/` | build output: `poseidon_{evaluator,data,texture,model,terrain,world}.*`, `loop.*` |

## Prerequisites

- **Emscripten SDK** (tested with 6.0.1). Installed at `C:\Users\fxrio\emsdk`.
- **CMake ≥ 3.25** and **Ninja** (installed via `pip install cmake ninja`).
- `web_env.sh` (repo root) puts all of these on `PATH` for a shell:
  ```sh
  source web_env.sh
  ```

## Build

Either path produces `dist/poseidon_evaluator.{js,wasm}`.

**Shell (fast iteration):**
```sh
source web_env.sh
OPT=-O2 bash web/build_evaluator.sh   # SQF interpreter   -> dist/poseidon_evaluator.*
OPT=-O2 bash web/build_data.sh        # data layer        -> dist/poseidon_data.*
OPT=-O2 bash web/build_texture.sh     # PAA -> WebGL2      -> dist/poseidon_texture.*
OPT=-O2 bash web/build_model.sh       # P3D -> WebGL2      -> dist/poseidon_model.*
OPT=-O2 bash web/build_terrain.sh     # WRP -> WebGL2      -> dist/poseidon_terrain.*
OPT=-O2 bash web/build_world.sh       # terrain+objects   -> dist/poseidon_world.*
OPT=-O2 bash web/build_loop.sh        # cooperative loop  -> dist/loop.*
```

**CMake (emcmake) — builds both targets:**
```sh
source web_env.sh
emcmake cmake -S web -B web/build -G Ninja -DWEB_DIST_DIR="$PWD/web/dist"
cmake --build web/build
```

## Run

Serve `web/` over HTTP (WASM needs http(s), not `file://`) and open `index.html`:
```sh
python -m http.server 8731 --bind 127.0.0.1 --directory web
# → http://127.0.0.1:8731/index.html
```

Node smoke test (no browser):
```js
require('./web/dist/poseidon_evaluator.js')().then(m => console.log(m.evalSqf('sin 30')));
```

## How the source closure was found

The evaluator core (`engine/Evaluator/*.cpp`) was compiled under `em++` and the
linker's undefined symbols were resolved one by one. The full closure turned out
to be tiny:

- Interpreter: `express.cpp`, `EvalState.cpp`, `EvaluatorHost.cpp`, `SqsRunner.cpp`,
  `Validate.cpp`, `MockObjects.cpp`, plus `Random/randomGen.cpp`.
- Foundation: `Framework/AppFrame.cpp` (`GlobalTickCount`, `ErrorMessage`),
  `Memory/FastAlloc.cpp` (pool allocator), `Common/Platform.cpp`
  (`strcmpi`/`stricmp`/`strnicmp` POSIX shims).

The engine's `EvaluatorRuntimeStubs.cpp` was replaced by
`src/evaluator_runtime_web.cpp` (correct namespace qualification + routes engine
allocations to Emscripten's allocator instead of the custom mimalloc heap). The
engine prelude `Foundation/PoseidonPCH.hpp` is force-included, mirroring the
native build.

## Next (per the plan)

Phase 3 continues: stand up a real WebGL2 graphics **backend** behind the engine's
`IGraphicsEngine` factory (port `EngineGL33` / add `PoseidonWebGL2`) — shaders →
`#version 300 es`, `glMapBuffer` → `glBufferSubData`, the depth/clip-space fix, and
wire the PAA texture path (proven here) into the engine's texture bank. Then Phase
4: full engine boot + asset delivery (the data + texture layers are already
proven) using the free Steam Demo data. See [`../WEB_PORT_PLAN.md`](../WEB_PORT_PLAN.md).
