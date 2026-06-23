// WebAssembly bridge for loading real Arma: Cold War Assault 3D models (P3D).
//
// Builds on the PoseidonFormats C-API (the same geometry-extraction surface that
// backs the Blender addon): the engine's ODOL/MLOD P3D loaders compiled to WASM,
// fed a real .p3d pulled from a demo PBO via the engine's bank reader. Returns a
// triangulated LOD mesh (positions / normals / uvs / indices) + material texture
// names for JS to render in WebGL2.

#include <cstdint>
#include <string>
#include <vector>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <PoseidonFormats/PoseidonFormats.h>

#include <Poseidon/Graphics/Textures/PAADecoder.hpp>
#include <Poseidon/IO/Streams/QBStream.hpp>

using emscripten::typed_memory_view;
using emscripten::val;

namespace
{
PF_HANDLE gModel = nullptr;

// Persisted mesh arrays for the most recently selected LOD (zero-copy views to JS).
std::vector<float> gPos, gNrm, gUv;
std::vector<int32_t> gIdx;
std::vector<int32_t> gTriMat; // material index per triangle
int gVertexCount = 0, gTriCount = 0;

// NOTE: we deliberately skip pf_init() — it creates the dummy graphics engine
// (font/text/SDL-input deps we don't build). Geometry loading (ODOL/MLOD ->
// Model mesh) needs none of it; the AppFrame globals come from
// evaluator_runtime_web.cpp's static init.

// Read one PBO entry's (decompressed) bytes. Returns false if not found.
bool ReadPboEntry(const std::string& pboPath, const std::string& entry, std::vector<char>& out)
{
    std::string base = pboPath;
    if (base.size() > 4 && base.compare(base.size() - 4, 4, ".pbo") == 0)
        base.resize(base.size() - 4);

    QFBank bank;
    if (!bank.open(base.c_str()) || !bank.Load() || !bank.FileExists(entry.c_str()))
        return false;
    QIFStreamB in;
    in.open(bank, entry.c_str());
    int n = in.rest();
    if (in.fail() || n <= 0)
        return false;
    out.assign((size_t)n, 0);
    in.read(out.data(), n);
    return !in.fail();
}

// Extract one PBO entry's bytes into a MEMFS file so pf_model_load can open it.
bool ExtractToMemfs(const std::string& pboPath, const std::string& entry, const std::string& dst)
{
    std::vector<char> buf;
    if (!ReadPboEntry(pboPath, entry, buf))
        return false;
    FILE* f = fopen(dst.c_str(), "wb");
    if (!f)
        return false;
    fwrite(buf.data(), 1, buf.size(), f);
    fclose(f);
    return true;
}

// Strip any "prefix\dir\..." path components from a material texture path to the
// bare entry name (OFP PBO entries are stored without the bank prefix).
std::string Basename(const std::string& p)
{
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

// Most-recently decoded texture (RGBA8888) — zero-copy view to JS.
Poseidon::DecodedImage gTex;

// True only for .paa (the newer format). .pac is the older paletted format and
// must decode via the PAC path (isPaa=false), or LoadPaaBin16 mis-parses it.
bool LooksPaa(const std::string& n)
{
    if (n.size() < 4)
        return false;
    std::string e = n.substr(n.size() - 4);
    for (char& c : e)
        c = (char)tolower((unsigned char)c);
    return e == ".paa";
}

// Resolve a model material's texture (e.g. "data\foo.pac") from a PBO and decode
// it to RGBA8888. Matches by bare entry name, so JS can try several candidate PBOs.
val DecodeTextureFromPbo(const std::string& pboPath, const std::string& matPath)
{
    std::string entry = Basename(matPath);
    std::vector<char> buf;
    val o = val::object();
    if (entry.empty() || !ReadPboEntry(pboPath, entry, buf))
    {
        o.set("ok", false);
        return o;
    }
    gTex = Poseidon::DecodePAABuffer(buf.data(), buf.size(), LooksPaa(entry));
    o.set("ok", gTex.valid());
    o.set("width", gTex.width);
    o.set("height", gTex.height);
    return o;
}

val TexRgbaView() { return val(typed_memory_view(gTex.rgba.size(), gTex.rgba.data())); }

val ModelInfo()
{
    val o = val::object();
    o.set("ok", gModel != nullptr);
    if (gModel)
    {
        o.set("format", std::string(pf_model_format(gModel) ? pf_model_format(gModel) : "?"));
        o.set("lodCount", pf_model_lod_count(gModel));
        float c[3] = {0, 0, 0};
        pf_model_bounding_center(gModel, c);
        val center = val::array();
        center.set(0, c[0]);
        center.set(1, c[1]);
        center.set(2, c[2]);
        o.set("center", center);
    }
    return o;
}

// Load a .p3d from a PBO (in MEMFS) and return model info.
val LoadP3DFromPbo(const std::string& pboPath, const std::string& entry)
{
    if (gModel)
    {
        pf_model_free(gModel);
        gModel = nullptr;
    }
    const char* tmp = "/work/_model.p3d";
    if (!ExtractToMemfs(pboPath, entry, tmp))
        return ModelInfo();
    gModel = pf_model_load(tmp);
    return ModelInfo();
}

// Pull a LOD's triangulated mesh into the persistent buffers. Returns counts +
// the LOD's material texture names.
val SelectLod(int lod)
{
    val o = val::object();
    o.set("ok", false);
    if (!gModel)
        return o;

    gVertexCount = pf_lod_vertex_count(gModel, lod);
    gTriCount = pf_lod_face_count(gModel, lod); // already triangulated (quads split)
    if (gVertexCount <= 0 || gTriCount <= 0)
        return o;

    gPos.assign((size_t)gVertexCount * 3, 0.f);
    gNrm.assign((size_t)gVertexCount * 3, 0.f);
    gUv.assign((size_t)gVertexCount * 2, 0.f);
    gIdx.assign((size_t)gTriCount * 3, 0);
    gTriMat.assign((size_t)gTriCount, 0);

    pf_lod_get_vertices(gModel, lod, gPos.data());
    pf_lod_get_normals(gModel, lod, gNrm.data());
    pf_lod_get_uvs(gModel, lod, gUv.data());
    pf_lod_get_faces(gModel, lod, gIdx.data());
    pf_lod_get_face_materials(gModel, lod, gTriMat.data());

    o.set("ok", true);
    o.set("lod", lod);
    o.set("resolution", pf_model_lod_resolution(gModel, lod));
    o.set("vertexCount", gVertexCount);
    o.set("triCount", gTriCount);

    int matCount = pf_lod_material_count(gModel, lod);
    o.set("materialCount", matCount);
    val mats = val::array();
    for (int m = 0; m < matCount; ++m)
    {
        const char* t = pf_lod_material_texture(gModel, lod, m);
        mats.set(m, std::string(t ? t : ""));
    }
    o.set("materials", mats);
    return o;
}

val PosView() { return val(typed_memory_view(gPos.size(), gPos.data())); }
val NrmView() { return val(typed_memory_view(gNrm.size(), gNrm.data())); }
val UvView() { return val(typed_memory_view(gUv.size(), gUv.data())); }
val IdxView() { return val(typed_memory_view(gIdx.size(), gIdx.data())); }
val TriMatView() { return val(typed_memory_view(gTriMat.size(), gTriMat.data())); }
} // namespace

EMSCRIPTEN_BINDINGS(poseidon_model)
{
    emscripten::function("loadP3DFromPbo", &LoadP3DFromPbo);
    emscripten::function("selectLod", &SelectLod);
    emscripten::function("posView", &PosView);
    emscripten::function("nrmView", &NrmView);
    emscripten::function("uvView", &UvView);
    emscripten::function("idxView", &IdxView);
    emscripten::function("triMatView", &TriMatView);
    emscripten::function("decodeTextureFromPbo", &DecodeTextureFromPbo);
    emscripten::function("texRgbaView", &TexRgbaView);
}
