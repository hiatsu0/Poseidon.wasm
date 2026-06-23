// Stage-2 link stubs: the symbols the WASM engine build references but doesn't
// provide because their defining files are excluded (Win32/x86 custom heap, the
// recursive-mutex static initializer, renderdoc, master-server). Only the
// boot-critical *data* globals must be real (the linker can't auto-stub data);
// the excluded *functions* (renderdoc, master-server, opus voice, legacy SIMD
// vertex transforms) are off the boot path and link as runtime stubs.

#include <Poseidon/Foundation/platform.hpp>
#include <Poseidon/Foundation/Memory/CheckMem.hpp>
#include <Poseidon/Foundation/Memory/MemFreeReq.hpp>
#include <Poseidon/Foundation/Framework/AppFrame.hpp>

namespace Poseidon::Foundation
{
// The global heap function tables (normally from MemTable.cpp / JimboAllocator.cpp,
// both Win32/mimalloc-coupled and excluded). Default-constructed MemFunctions
// routes engine allocations to the CRT (Emscripten's allocator).
static MemFunctions GWebMemFunctions;
MemFunctions* GMemFunctionsPtr = &GWebMemFunctions;
MemFunctions* GSafeMemFunctionsPtr = &GWebMemFunctions;

// Memory-subsystem entry points from the excluded custom-heap files. The custom
// heap is bypassed (we use Emscripten's allocator), so these are no-ops. Several
// are reached during static init (globals self-register a free-on-demand handler),
// so they must be real definitions, not link-time abort stubs.
void RegisterMemoryFreeOnDemand(IMemoryFreeOnDemand*) {}
size_t MemoryFrameMaintenance() { return 0; }
void MemoryDone() {}
void DDTerm() {}
void WarningMessageLevel(ErrorMessageLevel, const char*, void*) {}
} // namespace Poseidon::Foundation

// global namespace (mangled _Z13MemoryCleanUpv)
void MemoryCleanUp() {}
