// Web no-op stub for the RenderDoc in-app capture trigger.
//
// engine/Poseidon/Graphics/Shared/RenderDocCapture.cpp is excluded from the
// web build (it LoadLibrary's renderdoc.dll — a Windows desktop GPU debugger
// with no browser equivalent).  EngineGL33::Init3DState() unconditionally calls
// RdcCapture::Init(), and the `triRdcCapture` script command calls the rest, so
// without these symbols the build aborts with "missing function" on first use.
//
// On the desktop, every entry point already silently no-ops when renderdoc.dll
// isn't loaded; the web stub simply makes that the permanent behaviour.

#include <Poseidon/Graphics/Shared/RenderDocCapture.hpp>

namespace Poseidon
{
namespace RdcCapture
{
bool Init() { return false; }
bool Available() { return false; }
void SetPathTemplate(const char* /*prefix*/) {}
void Trigger() {}
const char* LastCapturePath() { return ""; }
} // namespace RdcCapture
} // namespace Poseidon
