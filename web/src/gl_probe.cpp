// Probe: which GL function pointers does SDL_GL_GetProcAddress resolve under
// emscripten? Creates an ES3 context like EngineGL33 does, then reports null /
// non-null for the functions used in InitPixelShaders' bind lambda.
#include <SDL3/SDL.h>
#include <emscripten.h>
#include <cstdio>

static void report(const char* name)
{
    void* p = (void*)SDL_GL_GetProcAddress(name);
    printf("PROBE %-28s %s\n", name, p ? "OK" : "NULL <<<");
    fflush(stdout);
}

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO)) { printf("SDL_Init failed: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* w = SDL_CreateWindow("probe", 320, 240, SDL_WINDOW_OPENGL);
    if (!w) { printf("CreateWindow failed: %s\n", SDL_GetError()); return 1; }
    SDL_GLContext ctx = SDL_GL_CreateContext(w);
    if (!ctx) { printf("CreateContext failed: %s\n", SDL_GetError()); return 1; }
    printf("PROBE context created\n");

    const char* fns[] = {
        "glGetUniformBlockIndex", "glUniformBlockBinding", "glUseProgram",
        "glGetUniformLocation", "glUniform1i", "glLinkProgram", "glCreateProgram",
        "glAttachShader", "glGetProgramiv", "glGetProgramInfoLog",
        "glGenBuffers", "glBindBuffer", "glBufferData", "glBindBufferBase",
        "glProgramParameteri", "glGetProgramBinary",
    };
    for (const char* f : fns) report(f);
    printf("PROBE done\n");
    return 0;
}
