// Small symbol stubs the web game build needs that live in source files excluded
// from the web engine lib (the custom allocators, x86 FPU setup, crash handler).
// The render harness never hit these because it bypassed app boot; the real
// GameApplication boot calls them, so provide safe no-ops / inert values.

#include <Poseidon/Foundation/Platform/InitBridge.hpp>
#include <Poseidon/Foundation/Platform/CrashHandler.hpp>
#include <Poseidon/Foundation/Memory/MemFreeReq.hpp>

// --- Memory system readiness + FPU (JimboAllocator.cpp / MemTable.cpp /
// FPUSetup.cpp, all excluded on web; web uses the default malloc-backed
// MemFunctions from engine_stubs.cpp) ---------------------------------------
void SetMemorySystemReady(bool /*ready*/) {}
void SetFlushToZero() {}

// --- Process-wide memory budget API (defined in the excluded JimboAllocator.cpp).
// The web build doesn't run the custom allocator's budget enforcement; report
// inert values so the boot-time RAM autodetect + per-frame maintenance no-op. ---
namespace Poseidon
{
namespace Foundation
{
void SetProcessMemoryLimits(size_t /*softBytes*/, size_t /*hardBytes*/) {}

ProcessMemoryStats MemoryProcessStats() { return ProcessMemoryStats{}; }

int MemorySnapshotDomains(MemoryDomainStat* /*out*/, int /*maxOut*/) { return 0; }

size_t MemoryEnforceBudgets() { return 0; }

// Report a modest fixed RAM figure so graphics-quality autodetect picks sensible
// mid-range defaults (the 2001-era demo needs a tiny fraction of this anyway).
size_t QueryPhysicalMemoryBytes() { return size_t(2) * 1024 * 1024 * 1024; }

// Crash handler is Windows/desktop-only (CrashHandler.cpp excluded); nothing to
// install in the browser.
void InstallCrashHandler(const char* /*crashDir*/) {}
} // namespace Foundation
} // namespace Poseidon
