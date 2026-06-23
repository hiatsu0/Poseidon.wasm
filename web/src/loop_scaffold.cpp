// Phase 2 proof: cooperative main loop in the browser.
//
// The #1 browser-port blocker is that the engine drives a blocking
// `while (!m_closeRequest) { AppIdle(); HandleEvents(); }` loop
// (GameApplication::RunMainLoop), which never yields to the browser event loop.
// Emscripten requires the loop body to be a callback registered with
// emscripten_set_main_loop, returning control each frame.
//
// This scaffold is that harness, built with the engine's actual windowing lib
// (SDL3, via Emscripten's sdl3 port) and a WebGL2 (GLES3) context — the same
// SDL_GL_SetAttribute shape EngineGL33.cpp uses, but ES profile (the Phase-3
// CORE->ES change). It mirrors the engine's frame structure faithfully:
//   - HandleEvents()  -> SDL event poll
//   - AppIdle()       -> clamped deltaT + fixed-timestep simulate + render
//   - the nested boot pump (`while (ProgressScript) I_AM_ALIVE()`) becomes a
//     Boot phase inside the single cooperative loop that transitions to Gameplay
//
// It is NOT the real engine renderer (that is Phase 3) — it is the loop/window/
// GL-context foundation the real RunMainLoop callback plugs into.

#include <cmath>
#include <cstdio>

#include <SDL3/SDL.h>
#include <GLES3/gl3.h>
#include <emscripten.h>
#include <emscripten/html5.h>

namespace
{
SDL_Window* gWindow = nullptr;
SDL_GLContext gGL = nullptr;
GLuint gProg = 0, gVAO = 0, gVBO = 0;
GLint gLocAngle = -1, gLocTint = -1;

bool gClose = false;
int gFrame = 0;
Uint64 gLastMs = 0;

// Engine sim cadence: the world simulates in clamped real-time; we drive a fixed
// 50 Hz accumulator (matches the engine's frame pacing target) with leftover time
// carried as render interpolation — the GameLoop.cpp pattern.
const double kFixedStep = 1.0 / 50.0;
double gAccumulator = 0.0;
double gSimTime = 0.0;
int gFixedTicks = 0;

enum class Phase
{
    Boot,
    Gameplay
};
Phase gPhase = Phase::Boot;
double gBootProgress = 0.0; // 0..1, stands in for startup.sqs ProgressScript

// FPS measurement for the HUD.
double gFpsAccum = 0.0;
int gFpsFrames = 0;
double gFps = 0.0;

// Minimal GLSL ES 3.00 program — this is the WebGL2 shader target Phase 3 ports
// the engine's `#version 330` shaders to. A spinning triangle proves the context
// + pipeline are live.
const char* kVtx = R"(#version 300 es
precision highp float;
layout(location=0) in vec2 aPos;
layout(location=1) in vec3 aCol;
uniform float uAngle;
out vec3 vCol;
void main() {
    float s = sin(uAngle), c = cos(uAngle);
    mat2 r = mat2(c, -s, s, c);
    gl_Position = vec4(r * aPos, 0.0, 1.0);
    vCol = aCol;
})";

const char* kFrag = R"(#version 300 es
precision highp float;
in vec3 vCol;
uniform float uTint;
out vec4 oColor;
void main() { oColor = vec4(vCol * uTint, 1.0); })";

GLuint Compile(GLenum type, const char* src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        printf("shader compile error: %s\n", log);
    }
    return s;
}

void InitGL()
{
    GLuint vs = Compile(GL_VERTEX_SHADER, kVtx);
    GLuint fs = Compile(GL_FRAGMENT_SHADER, kFrag);
    gProg = glCreateProgram();
    glAttachShader(gProg, vs);
    glAttachShader(gProg, fs);
    glLinkProgram(gProg);
    gLocAngle = glGetUniformLocation(gProg, "uAngle");
    gLocTint = glGetUniformLocation(gProg, "uTint");

    // pos.xy, col.rgb interleaved
    const float verts[] = {
        0.0f,  0.6f,  0.2f, 0.8f, 1.0f, // top
        -0.6f, -0.5f, 1.0f, 0.5f, 0.2f, // left
        0.6f,  -0.5f, 0.4f, 1.0f, 0.4f, // right
    };
    glGenVertexArrays(1, &gVAO);
    glBindVertexArray(gVAO);
    glGenBuffers(1, &gVBO);
    glBindBuffer(GL_ARRAY_BUFFER, gVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);
}

// Mirrors RenderFrame() → GWorld->Simulate(). Fixed-step advance of "the world".
void Simulate(double dt)
{
    if (gPhase == Phase::Boot)
    {
        // Stand-in for the startup.sqs progress pump (I_AM_ALIVE loop). Advances
        // ~1.5s of boot, then transitions into the gameplay loop — exactly how
        // RunMainLoop drains ProgressScript before entering the main while-loop.
        gBootProgress += dt / 1.5;
        if (gBootProgress >= 1.0)
        {
            gBootProgress = 1.0;
            gPhase = Phase::Gameplay;
        }
    }
    else
    {
        gSimTime += dt;
    }
    gFixedTicks++;
}

void Render()
{
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(gWindow, &w, &h);
    glViewport(0, 0, w, h);

    if (gPhase == Phase::Boot)
    {
        // "Loading" — dim pulsing clear, no geometry yet.
        float p = (float)gBootProgress;
        glClearColor(0.02f + 0.04f * p, 0.03f, 0.06f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    else
    {
        glClearColor(0.04f, 0.06f, 0.10f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(gProg);
        glUniform1f(gLocAngle, (float)gSimTime);
        glUniform1f(gLocTint, 0.7f + 0.3f * std::sin((float)gSimTime * 3.0f));
        glBindVertexArray(gVAO);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
}

// The cooperative frame callback — the body of the would-be while(!m_closeRequest)
// loop, run once per browser animation frame instead of spinning.
void MainFrame()
{
    // 1. HandleEvents() — SDL event pump (input/focus/resize/close).
    SDL_Event e;
    while (SDL_PollEvent(&e))
    {
        if (e.type == SDL_EVENT_QUIT)
            gClose = true;
        else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE)
            gClose = true;
    }
    if (gClose)
    {
        emscripten_cancel_main_loop();
        return;
    }

    // 2. AppIdle() timing: real delta, clamped (engine does saturateMin(deltaT, 0.3)).
    //    NOTE: the engine's frame-pacing Sleep() calls (GameLoop.cpp:120/134/201)
    //    are removed here — the browser paces us via requestAnimationFrame.
    Uint64 now = SDL_GetTicks();
    double deltaT = (now - gLastMs) / 1000.0;
    gLastMs = now;
    if (deltaT > 0.3)
        deltaT = 0.3;

    // 3. Fixed-timestep simulate (accumulator).
    gAccumulator += deltaT;
    while (gAccumulator >= kFixedStep)
    {
        Simulate(kFixedStep);
        gAccumulator -= kFixedStep;
    }

    // 4. Render + present.
    Render();
    SDL_GL_SwapWindow(gWindow);

    gFrame++;

    // HUD readout (~10x/s) so the page (and headless tests) can see progress.
    gFpsAccum += deltaT;
    gFpsFrames++;
    if (gFpsAccum >= 0.1)
    {
        gFps = gFpsFrames / gFpsAccum;
        gFpsAccum = 0.0;
        gFpsFrames = 0;
        const char* phase = (gPhase == Phase::Boot) ? "BOOT" : "GAMEPLAY";
        int bootPct = (int)(gBootProgress * 100);
        EM_ASM(
            {
                var el = document.getElementById('hud');
                if (el)
                    el.textContent = 'phase=' + UTF8ToString($0) + '  frame=' + $1 + '  fixedTicks=' + $2 +
                                     '  simTime=' + $3.toFixed(2) + 's  fps=' + $4.toFixed(0) +
                                     '  boot=' + $5 + '%';
            },
            phase, gFrame, gFixedTicks, gSimTime, gFps, bootPct);
    }
}
} // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        printf("SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    // Mirror EngineGL33.cpp's context request, but ES 3.0 = WebGL2 (Phase-3 change).
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    gWindow = SDL_CreateWindow("Poseidon web loop", 800, 600, SDL_WINDOW_OPENGL);
    if (!gWindow)
    {
        printf("SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }
    gGL = SDL_GL_CreateContext(gWindow);
    if (!gGL)
    {
        printf("SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return 1;
    }

    printf("GL_VERSION:  %s\n", (const char*)glGetString(GL_VERSION));
    printf("GL_RENDERER: %s\n", (const char*)glGetString(GL_RENDERER));
    InitGL();

    gLastMs = SDL_GetTicks();
    // fps=0 -> drive from requestAnimationFrame; simulate_infinite_loop=true so
    // main() does not return (and locals stay alive) — the canonical pattern.
    emscripten_set_main_loop(MainFrame, 0, 1);
    return 0;
}
