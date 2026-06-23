// Minimal runtime anchor for the standalone WASM evaluator build.
//
// The full Poseidon engine defines these globals via its memory + application
// framework. The standalone evaluator links none of that, so we provide default
// instances here — the same role engine/Evaluator/EvaluatorRuntimeStubs.cpp
// plays, but with correct namespace qualification (the engine stub assumes a
// `using namespace Poseidon::Foundation` that only holds inside the engine).

#include <Poseidon/Foundation/platform.hpp>
#include <Poseidon/Foundation/Memory/CheckMem.hpp>
#include <Poseidon/Foundation/Framework/AppFrame.hpp>
#include <Poseidon/Foundation/Strings/RString.hpp>

namespace Poseidon::Foundation
{
// Default heap function table — routes engine allocations straight to the CRT
// (Emscripten's allocator), bypassing the custom mimalloc-backed global heap.
static MemFunctions GWebDefaultMemFunctions;
MemFunctions* GMemFunctionsPtr = &GWebDefaultMemFunctions;
MemFunctions* GSafeMemFunctionsPtr = &GWebDefaultMemFunctions;

// Default per-frame application hooks (no game loop in the headless evaluator).
static AppFrameFunctions GWebDefaultAppFrame;
AppFrameFunctions* CurrentAppFrameFunctions = &GWebDefaultAppFrame;
} // namespace Poseidon::Foundation

// Referenced by the engine's EvaluatorRuntimeAnchor; provide it so either anchor
// resolves against this translation unit.
void EnsureEvaluatorRuntimeStubsLinked() {}

// Custom-heap readiness flag (engine/Poseidon/Foundation/Platform/InitBridge.hpp).
// We bypass the custom mimalloc-backed heap (MemTable.cpp is Windows-coupled and
// not built), so this is a no-op — allocations go straight to Emscripten's malloc.
void SetMemorySystemReady(bool /*ready*/) {}

// Engine globals the asset loaders link against but do not use for geometry. The
// graphics Engine + dummy backend pull in font/text/SDL-input, and the real
// application object is the whole game — neither is needed to parse a P3D mesh,
// so provide null pointers and a pass-through stringtable.
namespace Poseidon
{
class Engine;
class Application;
Engine* GEngine = nullptr;
Application* GApp = nullptr;
RString LocalizeString(const char* str) { return str; }
} // namespace Poseidon
