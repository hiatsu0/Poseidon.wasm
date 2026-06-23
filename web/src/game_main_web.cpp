// Web entry point for the CWA demo client (replaces apps/cwr/GameDemo/WinMain.cpp).
//
// The desktop WinMain installs a crash handler + attaches a console, then runs
// GameDemoApplication. In the browser we instead:
//   - chdir to /game, where file_packager preloaded the demo data (DTA/*.pbo,
//     BIN/CONFIG.BIN, AddOns, demo island, Missions) into MEMFS. The engine
//     resolves its file banks relative to the working directory.
//   - run with --max-threads 1 so enkiTS's TaskScheduler::Initialize(1) creates
//     ZERO worker threads (everything on the calling thread) — emscripten has no
//     pthreads in this build, so spawning a std::thread would abort.
//   - GameApplication::Run -> RunBootstrap -> RunAfterArgumentParsing does the full
//     init, then RunMainLoop hands the frame clock to emscripten_set_main_loop
//     (see the __EMSCRIPTEN__ branch in GameApplication.cpp).

#include <unistd.h> // chdir
#include <cstdio>

#include <emscripten.h>

#include "GameDemoApplication.hpp"

static void hud(const char* s)
{
    EM_ASM({ var e = document.getElementById('hud'); if (e) e.textContent = UTF8ToString($0); }, s);
}

int main()
{
    printf("web boot: chdir(/game)\n");
    if (chdir("/game") != 0)
        printf("WARN: chdir(/game) failed — data may not resolve\n");

    hud("booting CWA demo — initializing engine + loading config...");

    static GameDemoApplication app;

    // argv: program name + single-thread cap (no pthreads in this build).
    static char a0[] = "PoseidonGameDemo";
    static char a1[] = "--max-threads";
    static char a2[] = "1";
    char* argv[] = {a0, a1, a2, nullptr};
    const int argc = 3;

    printf("web boot: GameDemoApplication::Run\n");
    int rc = app.Run(argc, argv);
    printf("web boot: Run returned %d (main loop is async; this is normal)\n", rc);
    return rc;
}
