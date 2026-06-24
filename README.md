# Poseidon.wasm

**Play *ARMA: Cold War Assault* in your browser — no install.** A WebAssembly port of
Bohemia Interactive's open-source [CWR](https://github.com/BohemiaInteractive/CWR)
engine (codename *Poseidon*). The whole C++ engine — rendering, physics, AI, vehicles,
and the original mission scripting — is compiled to WebAssembly and runs natively in
the browser at a locked 60 FPS via WebGL2 + Web Audio.

### ▶ Play it: https://motionmark.itch.io/poseidonwasm

> Unofficial and not affiliated with or endorsed by Bohemia Interactive. This is a
> community **port** — exactly the kind of thing the upstream project
> [invites](README.upstream.md): *"for ports and community work, fork the code."*

---

## What this is

This repository is the full [CWR / Poseidon engine source](README.upstream.md)
(GPL-3.0) **plus** a web-port layer under [`web/`](web/) that compiles it to
WebAssembly with [Emscripten](https://emscripten.org/). The port is almost entirely
WASM: the `~9.6 MB game.wasm` *is* the engine; JavaScript is only emscripten's loader
and the browser bridges (WebGL2 / Web Audio / SDL3) — there is **no game logic in JS**.

It boots the real `GameDemoApplication` end-to-end: mounts the PBO banks, parses
`CONFIG.BIN`, builds the world, and runs the menu + a playable single mission with
sound, correct colours, and a clean 60 FPS.

All port-specific source changes are guarded behind `#ifdef __EMSCRIPTEN__`, so the
native build is unaffected. The notable web-only pieces:

- WebGL2 retarget of the GL33 renderer (GLSL ES 3.00, no buffer mapping, no S3TC-size
  vertex attributes, glad version promotion, etc.)
- `emscripten_set_main_loop` conversion of the blocking desktop main loop
- Single-threaded operation (no pthreads), with audio streaming pumped inline
- Real OpenAL audio via emscripten's Web Audio backend (context at 44.1 kHz to match
  the music; EFX/Doppler disabled to suit Web Audio)

## What's modified vs. new — the native build is untouched

The port is deliberately surgical: a build/runtime layer under [`web/`](web/) plus a
handful of small edits to existing engine files. **Every engine edit is wrapped in
`#ifdef __EMSCRIPTEN__`, so a native (desktop) build is byte-for-byte unaffected** —
those lines only compile in for the WebAssembly target.

**New files — all under [`web/`](web/):** the entry point (`web/src/game_main_web.cpp`),
web link/runtime stubs (`game_stubs_web.cpp`, `renderdoc_stub_web.cpp`,
`engine_stubs.cpp`, `pocritical_web.cpp`, …), vendored headers the build needs
(`web/thirdparty/`, including a minimal `AL/efx.h`), the build/deploy scripts, and the
public page (`web/play.html`).

**Modified existing files (~16, every change `#ifdef __EMSCRIPTEN__`-guarded):**

| Area | Files | What changed |
|---|---|---|
| Renderer | `engine/PoseidonGL33/EngineGL33*.cpp`, `GL33BindCache.cpp`, `GLVertexAttribLayouts.hpp`, `TextureGL33_*.cpp` | GLSL ES 3.00 retarget; windowed mode; BGRA→RGBA vertex colours; packed-pixel conversion; drop a synchronous WebGL2 readback on the hot bind path; skip redundant per-draw UBO uploads |
| Audio | `engine/PoseidonOpenAL/SoundSystemOAL.{cpp,hpp}`, `OpenALRuntime.hpp`, `WaveStreamingBuffers.hpp` | static-bind OpenAL loader (no `dlopen`); 44.1 kHz Web Audio context; Doppler/EFX disabled; inline (thread-free) OGG streaming; NaN-sanitised AudioParams |
| Engine core | `engine/Poseidon/Graphics/Core/GLBufferMap.hpp` | CPU-staging shim — WebGL2 has no buffer mapping |
| GL loader | `thirdparty/glad/src/gl.c` | promote the detected GL version so WebGL2 loads all ES-3.0 entrypoints |
| App | `apps/cwr/Game/GameApplication.cpp` | `emscripten_set_main_loop` conversion of the blocking main loop; web audio-backend selection |

To see exactly what changed, diff against upstream
[BohemiaInteractive/CWR](https://github.com/BohemiaInteractive/CWR) (see
[`README.upstream.md`](README.upstream.md)), or grep the tree for `__EMSCRIPTEN__`.

## Getting the game data (required to run)

The engine needs game data, which is **not in this repository** and is **not** GPL —
it's licensed separately under **APL-SA**. Get the **free** demo:

- *ARMA: Cold War Assault Remastered* Demo on Steam: <https://store.steampowered.com/app/4819000>

Then package it into the browser filesystem (see [Building](#building)). Keep the data
out of any redistribution; share the *tooling*, not Bohemia's assets.

## Building

You need the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html)
(tested with 6.0.1). Edit `web/web_env.sh` to point at your `emsdk`, then:

```sh
source web/web_env.sh                          # emcc/em++ + cmake/ninja onto PATH

# 1) Engine library (the bulk of the engine), at -O2:
OPT=-O2 bash web/build_engine_lib.sh

# 2) Renderer + app + audio + SQF objects, at -O2:
bash web/_localdata/rebuild_o2_rest.sh

# 3) Link the wasm (also applies the audio-lookahead patch):
bash web/_localdata/relink_game.sh
```

Package the demo data once with emscripten's `file_packager` (mount at `/game`):

```sh
python "$EMSDK/upstream/emscripten/tools/file_packager.py" web/_localdata/gamedata.data \
  --preload "<your-staged-demo-dir>@/game" --js-output=web/_localdata/gamedata.js
```

Serve and play locally:

```sh
python web/_localdata/serve_nocache.py         # http://127.0.0.1:8741/game.html
```

> The web build is currently a set of shell scripts grown during the port rather than
> a unified CMake/emscripten target — see [`web/`](web/) for the pieces. Folding it
> into a single target is a welcome contribution.

## Deploying a public demo

See [`web/DEPLOY.md`](web/DEPLOY.md): `bash web/_localdata/build_deploy.sh` assembles a
static `web/deploy/` folder (page + wasm + data + caching headers) ready for itch.io,
Netlify, or a CDN. The public page lives in [`web/play.html`](web/play.html).

## Licensing & trademarks

- **Engine / this repo's source:** GNU GPL-3.0-or-later, with Bohemia's Section-7
  additional terms — see [`LICENSE`](LICENSE). Port changes are under the same license.
- **Game data:** © Bohemia Interactive, **APL-SA**, **not included here** — bring your
  own free demo (above).
- **Trademarks:** “ARMA” and “Operation Flashpoint” are trademarks of their owners and
  are **not** granted by any license here. This project is named *Poseidon.wasm* and
  does not present itself as “Arma” or as an official Bohemia product, per the upstream
  [rename requirement](README.upstream.md).
- Vendored web build-deps in [`web/thirdparty/`](web/thirdparty) (spdlog, fmt, cJSON,
  enkiTS, Dear ImGui, CLI11, stb, OpenAL-EFX headers) are under their own permissive
  licenses; engine third-party notices are in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

## Credits

The engine and this game are the work of **Bohemia Interactive** and the CWR project —
see [`CREDITS.md`](CREDITS.md) and the original [`README.upstream.md`](README.upstream.md).
This port just compiles their open-source engine to the browser.
