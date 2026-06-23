// Stage-3/4 milestone probe: drive the engine's REAL renderer (EngineGL33)
// through its OWN frame pipeline in WebGL2, via emscripten_set_main_loop.
//
// CreateEngineGL33() constructs EngineGL33, which (now WebGL2-retargeted) opens
// an SDL3 window + ES-3.0/WebGL2 context, loads GL, and runs InitGL() — compiling
// the ported #version-300-es shaders and building its render targets.
//
// Each tick we drive the engine's real present path rather than a hand-rolled
// glClear: Clear() opens the frame + clears the engine's offscreen target and
// primes material/shader state, FinishDraw() closes the frame, NextFrame()
// resolves SSAA into the default framebuffer and swaps. This exercises the
// engine's actual clear -> material -> resolve -> present pipeline in WebGL2.

#include <cmath>
#include <cstdio>

#include <emscripten.h>

#include <Poseidon/Graphics/Core/Engine.hpp>
#include <Poseidon/Graphics/Core/EngineFactory.hpp>
#include <Poseidon/Graphics/Rendering/Colors.hpp>

static Poseidon::Engine* gEngine = nullptr;
static int gFrame = 0;

static void setHud(const char* s)
{
    EM_ASM({ var e = document.getElementById('hud'); if (e) e.textContent = UTF8ToString($0); }, s);
}

static void frame()
{
    const float t = gFrame * 0.02f;
    const int g = static_cast<int>((0.20f + 0.15f * std::sin(t)) * 255.0f);
    const int b = static_cast<int>((0.35f + 0.15f * std::cos(t * 0.7f)) * 255.0f);
    const Poseidon::PackedColor col(26, g, b, 255);

    gEngine->Clear(/*clearZ*/ true, /*clear*/ true, col); // open frame + clear engine target
    gEngine->FinishDraw();                                 // close frame (no draws this probe)
    gEngine->NextFrame();                                  // resolve SSAA + swap + rebind target

    gFrame++;
    if (gFrame % 12 == 0)
    {
        char buf[160];
        snprintf(buf, sizeof(buf),
                 "engine pipeline live — EngineGL33 Clear/FinishDraw/NextFrame, frame %d in WebGL2", gFrame);
        setHud(buf);
    }
}

int main()
{
    printf("creating EngineGL33...\n");
    gEngine = Poseidon::CreateEngineGL33(800, 600, /*windowed*/ true, /*bpp*/ 32);
    printf("CreateEngineGL33 -> %p\n", (void*)gEngine);
    if (!gEngine)
    {
        setHud("EngineGL33 creation FAILED (see console)");
        return 1;
    }
    setHud("EngineGL33 constructed — driving its real frame pipeline in WebGL2");
    emscripten_set_main_loop(frame, 0, 1);
    return 0;
}
