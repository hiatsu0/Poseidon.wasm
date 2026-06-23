// WebAssembly bridge for loading the real Operation Flashpoint island terrain.
//
// The engine's own WRP world reader (World/Terrain/WrpReader — OPRW/RVW) compiled
// to WASM, fed the demo island's `demo.wrp`. Returns the heightmap grid + surface
// texture table + per-cell texture indices for JS to build a terrain mesh in
// WebGL2. Surface textures are resolved from a PBO and decoded with the engine's
// PAA decoder (reused from the texture proof).

#include <cstdint>
#include <string>
#include <vector>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <Poseidon/World/Terrain/WrpReader.hpp>
#include <Poseidon/Graphics/Textures/PAADecoder.hpp>
#include <Poseidon/IO/Streams/QBStream.hpp>

using emscripten::typed_memory_view;
using emscripten::val;

namespace
{
Poseidon::WrpReader gWrp;
bool gLoaded = false;
Poseidon::DecodedImage gTex;

std::string Basename(const std::string& p)
{
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}
bool LooksPaa(const std::string& n)
{
    if (n.size() < 4)
        return false;
    std::string e = n.substr(n.size() - 4);
    for (char& c : e)
        c = (char)tolower((unsigned char)c);
    return e == ".paa";
}

// Load a WRP (in MEMFS) and report its dimensions + tables.
val LoadWrp(const std::string& path)
{
    gLoaded = gWrp.Load(path.c_str());
    val o = val::object();
    o.set("ok", gLoaded);
    if (!gLoaded)
    {
        o.set("error", std::string(gWrp.GetError() ? gWrp.GetError() : "load failed"));
        return o;
    }
    o.set("format", std::string(gWrp.GetFormatName() ? gWrp.GetFormatName() : "?"));
    o.set("gridX", gWrp.GetGridX());
    o.set("gridZ", gWrp.GetGridZ());
    o.set("terrainX", gWrp.GetTerrainX());
    o.set("terrainZ", gWrp.GetTerrainZ());
    o.set("minHeight", gWrp.GetMinHeight());
    o.set("maxHeight", gWrp.GetMaxHeight());
    o.set("textureCount", gWrp.GetTextureCount());
    o.set("objectCount", gWrp.GetObjectCount());

    val textures = val::array();
    for (int i = 0; i < gWrp.GetTextureCount(); ++i)
    {
        const char* n = gWrp.GetTextureName(i);
        textures.set(i, std::string(n ? n : ""));
    }
    o.set("textures", textures);
    return o;
}

// Heightmap as a Float32 view (gridX*gridZ, row-major z*gridX + x), in metres.
val HeightView()
{
    if (!gLoaded)
        return val::null();
    return val(typed_memory_view((size_t)gWrp.GetHeightmapSize(), gWrp.GetHeightmapData()));
}

// Per-cell texture index table (OPRW: gridX*gridZ*2 bytes -> uint16 per cell).
val TexIndexView()
{
    const auto& ti = gWrp.GetTexIndices();
    return val(typed_memory_view((size_t)ti.Size(), ti.Data()));
}

// Decode a surface texture (e.g. "data\wsp.pac") from a PBO to RGBA8888.
val DecodeSurfaceTexture(const std::string& pboPath, const std::string& matPath)
{
    val o = val::object();
    std::string entry = Basename(matPath);
    std::string base = pboPath;
    if (base.size() > 4 && base.compare(base.size() - 4, 4, ".pbo") == 0)
        base.resize(base.size() - 4);

    QFBank bank;
    if (entry.empty() || !bank.open(base.c_str()) || !bank.Load() || !bank.FileExists(entry.c_str()))
    {
        o.set("ok", false);
        return o;
    }
    QIFStreamB in;
    in.open(bank, entry.c_str());
    int n = in.rest();
    if (in.fail() || n <= 0)
    {
        o.set("ok", false);
        return o;
    }
    std::vector<char> buf((size_t)n);
    in.read(buf.data(), n);
    gTex = Poseidon::DecodePAABuffer(buf.data(), (size_t)n, LooksPaa(entry));
    o.set("ok", gTex.valid());
    o.set("width", gTex.width);
    o.set("height", gTex.height);
    return o;
}

val TexRgbaView() { return val(typed_memory_view(gTex.rgba.size(), gTex.rgba.data())); }

// ── Object placements ──
std::string ObjectName(int i)
{
    if (!gLoaded || i < 0 || i >= gWrp.GetObjectCount())
        return "";
    const char* n = gWrp.GetObject(i).name;
    return n ? n : "";
}
val ObjectPos(int i)
{
    val a = val::array();
    if (gLoaded && i >= 0 && i < gWrp.GetObjectCount())
    {
        const auto& p = gWrp.GetObject(i).position;
        a.set(0, p.X());
        a.set(1, p.Y());
        a.set(2, p.Z());
    }
    return a;
}
} // namespace

EMSCRIPTEN_BINDINGS(poseidon_terrain)
{
    emscripten::function("loadWrp", &LoadWrp);
    emscripten::function("heightView", &HeightView);
    emscripten::function("texIndexView", &TexIndexView);
    emscripten::function("decodeSurfaceTexture", &DecodeSurfaceTexture);
    emscripten::function("texRgbaView", &TexRgbaView);
    emscripten::function("objectName", &ObjectName);
    emscripten::function("objectPos", &ObjectPos);
}
