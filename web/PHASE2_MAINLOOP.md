# Phase 2 — Main-loop inversion (design)

The #1 browser-port blocker: the engine drives a **blocking** main loop that never
returns to the browser event loop. Emscripten requires the per-frame work to be a
callback registered with `emscripten_set_main_loop`, yielding each frame.

This document is the concrete refactor, grounded in the real source. The working
proof that the target shape runs in a browser (SDL3 + WebGL2 + cooperative loop) is
`web/src/loop_scaffold.cpp` / `web/loop.html` — verified at 60 fps with a live
boot→gameplay transition.

## The real loop today

`apps/cwr/Game/GameApplication.cpp` → `GameApplication::RunMainLoop()`:

1. **Nested boot pump** (`GameApplication.cpp:904-911`) — drains the startup script
   *before* the main loop, by spinning frames:
   ```cpp
   while (Poseidon::ProgressScript) {
       I_AM_ALIVE();          // → ProgressSystem::Refresh() → Draw() → ProgressScript->Simulate()
       if (Poseidon::ProgressScript && Poseidon::ProgressScript->IsTerminated())
           Poseidon::ProgressScript.Free();
   }
   ```
2. **Main loop** — two `#ifdef`'d bodies (`:991` Windows, `:1186` non-Windows). The
   non-Windows body, minus the Trident/benchmark test scaffolding, is just:
   ```cpp
   while (!m_closeRequest) {
       PollStrictAbort();
       if (GEngine) { GEngine->HandleEvents(); if (!GEngine->IsOpen()) break; }
       Poseidon::AppIdle();              // simulate + render one frame
       mainFrameCounter++;
   }
   ```
3. **`Poseidon::AppIdle()`** (`engine/Poseidon/Core/Game/GameLoop.cpp:138`) computes a
   clamped real delta and renders:
   - `deltaT = (now - lastTime) * 0.001;` then `saturateMin(deltaT, 0.3);` (`GameLoop.cpp:207-215`)
   - when unfocused: `Sleep(50 - deltaTMs)` (`GameLoop.cpp:201`)
   - calls `RenderFrame(deltaT, enableDraw)` → `GWorld->Simulate(deltaT, enableDraw)` →
     GL draw + `SDL_GL_SwapWindow`
   - frame-pacing `Sleep()` for the FPS cap (`GameLoop.cpp:120, 134`)

## The blockers, concretely

| Blocker | Where | Fix |
| --- | --- | --- |
| Blocking `while (!m_closeRequest)` | `GameApplication.cpp:991 / :1186` | Move the loop **body** into a `GameFrame()` callback; register with `emscripten_set_main_loop(GameFrame, 0, true)`. |
| Frame-pacing `Sleep()` | `GameLoop.cpp:120, 134, 201` | Remove under Emscripten — the browser paces via `requestAnimationFrame` (the `fps=0` arg). Blocking the main thread with `Sleep` would freeze the tab. |
| Nested boot pump | `GameApplication.cpp:904` | Two options below. |
| `_exit(0)` / process-exit paths | `GameApplication.cpp:935` etc. | `emscripten_cancel_main_loop()` + `emscripten_force_exit`, or just stop the loop. |
| Watchdog `GDebugger.ProcessAlive()` | loop top, `:993` | No-op/disable under Emscripten (the watchdog thread model doesn't apply). |

## Recommended structure

A single cooperative callback with an explicit phase, so the nested boot pump
becomes part of the one loop (exactly what the scaffold demonstrates):

```cpp
// Emscripten build of GameApplication::RunMainLoop
enum class LoopPhase { BootScript, Playing };
static LoopPhase sPhase = LoopPhase::BootScript;

static void GameFrame()              // registered with emscripten_set_main_loop
{
    if (sPhase == LoopPhase::BootScript) {
        I_AM_ALIVE();                            // one progress-script step per frame
        if (!Poseidon::ProgressScript || Poseidon::ProgressScript->IsTerminated()) {
            Poseidon::ProgressScript.Free();
            GWorld->SetTitleEffect(nullptr);
            GWorld->SetCutEffect(nullptr);
            sPhase = LoopPhase::Playing;
        }
        return;
    }

    // Playing — the former while-body, no Sleep(), no watchdog
    if (GEngine) { GEngine->HandleEvents(); if (!GEngine->IsOpen()) { Stop(); return; } }
    Poseidon::AppIdle();                          // AppIdle with the Sleep()s compiled out
    if (m_closeRequest) Stop();
}

void GameApplication::RunMainLoop()   // Emscripten variant
{
    sPhase = LoopPhase::BootScript;
    emscripten_set_main_loop(GameFrame, 0 /*RAF*/, true /*simulate_infinite_loop*/);
    // does not return; locals that must persist move to members/statics
}
```

`AppIdle()`/`RenderFrame()` get the frame-pacing `Sleep()`s guarded out for
Emscripten (`#ifndef __EMSCRIPTEN__`), since pacing is external.

### Fallback for awkward nested pumps

The progress-script pump converts cleanly to a per-frame step (above). The *other*
synchronous "drive N frames now" sites — deferred MP connect (`:783/:835`),
re-mount self-tests, the screenshot/benchmark loops — are harder to turn inside
out. For those, **`-sASYNCIFY`** lets a synchronous helper call
`emscripten_sleep()`/yield mid-function without restructuring, at a code-size/perf
cost. Strategy: ship the main loop as a real callback (above); reach for ASYNCIFY
only for the residual nested pumps, and retire them to state machines over time.

## What the scaffold already proves (`web/loop.html`)

- `emscripten_set_main_loop(MainFrame, 0, 1)` runs at 60 fps, yielding each frame.
- SDL3 (Emscripten port) creates the window + a **WebGL2** (`OpenGL ES 3.0`) context —
  the same `SDL_GL_SetAttribute` shape as `EngineGL33.cpp:277`, with the ES profile
  (the Phase-3 CORE→ES change).
- The engine's frame timing is reproduced: clamped `deltaT` + a 50 Hz fixed-timestep
  accumulator; frame-pacing `Sleep()` removed.
- The nested boot pump is modeled as a `BOOT`→`GAMEPLAY` phase transition in the one
  loop.
- GLSL **ES 3.00** shaders compile and draw — the exact shader target Phase 3 ports
  the engine's `#version 330` shaders to.

## Next: Phase 3

Stand up a real WebGL2 graphics backend behind the existing `IGraphicsEngine`
factory (port `EngineGL33` or add `PoseidonWebGL2`): shaders → `#version 300 es`,
`glMapBuffer` → `glBufferSubData`, S3TC extension-gate + CPU PAA→RGBA fallback,
depth/clip-space fix. Then the `GameFrame` callback above drives the real renderer
instead of the scaffold triangle.
