// WebAssembly bridge for the whole OFP world: terrain + placed objects.
//
// Combines the engine's WRP world reader (heightmap + object placements) with the
// ODOL/MLOD P3D loader (PoseidonFormats) and PAA texture decoder — all compiled to
// WASM. JS reads the island heightmap, the 100k+ object placements (class name +
// transform), then loads each unique object model + textures and instances them on
// the terrain in WebGL2. One module so all of it shares a single MEMFS.

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <PoseidonFormats/PoseidonFormats.h>

#include <Poseidon/World/Terrain/WrpReader.hpp>
#include <Poseidon/Graphics/Textures/PAADecoder.hpp>
#include <Poseidon/IO/Streams/QBStream.hpp>

using emscripten::typed_memory_view;
using emscripten::val;

namespace
{
// ── shared helpers ──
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

Poseidon::DecodedImage gTex; // most-recently decoded texture (shared)

// ── terrain (WRP) ──
Poseidon::WrpReader gWrp;
bool gWrpLoaded = false;

// object instance arrays (built once after load)
std::vector<std::string> gObjNames; // unique model paths
std::vector<int32_t> gObjNameIdx;   // per-object -> index into gObjNames
std::vector<float> gObjMatrix;      // per-object GL 4x4 (column-major)

void BuildObjectInstances()
{
    int n = gWrp.GetObjectCount();
    gObjNames.clear();
    gObjNameIdx.assign((size_t)n, -1);
    gObjMatrix.assign((size_t)n * 16, 0.f);
    std::unordered_map<std::string, int> idxOf;
    for (int i = 0; i < n; ++i)
    {
        const Poseidon::WrpObjectInfo& o = gWrp.GetObject(i);
        const char* nm = o.name;
        std::string name = nm ? nm : "";
        auto it = idxOf.find(name);
        int ni;
        if (it == idxOf.end())
        {
            ni = (int)gObjNames.size();
            idxOf.emplace(name, ni);
            gObjNames.push_back(name);
        }
        else
            ni = it->second;
        gObjNameIdx[i] = ni;

        const auto& t = o.transform;
        float* m = &gObjMatrix[(size_t)i * 16];
        m[0] = (float)t(0, 0); m[1] = (float)t(1, 0); m[2] = (float)t(2, 0); m[3] = 0;   // aside (X)
        m[4] = (float)t(0, 1); m[5] = (float)t(1, 1); m[6] = (float)t(2, 1); m[7] = 0;   // up (Y)
        m[8] = (float)t(0, 2); m[9] = (float)t(1, 2); m[10] = (float)t(2, 2); m[11] = 0; // dir (Z)
        m[12] = o.position.X(); m[13] = o.position.Y(); m[14] = o.position.Z(); m[15] = 1;
    }
}

val LoadWrp(const std::string& path)
{
    gWrpLoaded = gWrp.Load(path.c_str());
    val o = val::object();
    o.set("ok", gWrpLoaded);
    if (!gWrpLoaded)
    {
        o.set("error", std::string(gWrp.GetError() ? gWrp.GetError() : "load failed"));
        return o;
    }
    BuildObjectInstances();
    o.set("format", std::string(gWrp.GetFormatName() ? gWrp.GetFormatName() : "?"));
    o.set("gridX", gWrp.GetGridX());
    o.set("gridZ", gWrp.GetGridZ());
    o.set("minHeight", gWrp.GetMinHeight());
    o.set("maxHeight", gWrp.GetMaxHeight());
    o.set("textureCount", gWrp.GetTextureCount());
    o.set("objectCount", gWrp.GetObjectCount());
    o.set("objectClassCount", (int)gObjNames.size());
    return o;
}
val HeightView()
{
    if (!gWrpLoaded)
        return val::null();
    return val(typed_memory_view((size_t)gWrp.GetHeightmapSize(), gWrp.GetHeightmapData()));
}
val ObjNameIdxView() { return val(typed_memory_view(gObjNameIdx.size(), gObjNameIdx.data())); }
val ObjMatrixView() { return val(typed_memory_view(gObjMatrix.size(), gObjMatrix.data())); }
val ObjectClasses()
{
    val a = val::array();
    for (size_t i = 0; i < gObjNames.size(); ++i)
        a.set((int)i, gObjNames[i]);
    return a;
}

// ── models (P3D) ──
PF_HANDLE gModel = nullptr;
std::vector<float> gPos, gNrm, gUv;
std::vector<int32_t> gIdx, gTriMat;

val ModelResult(bool ok)
{
    val o = val::object();
    o.set("ok", ok && gModel);
    if (gModel)
        o.set("lodCount", pf_model_lod_count(gModel));
    return o;
}
// Load a .p3d entry straight from a PBO (via MEMFS temp) and return lod count.
val LoadP3DFromPbo(const std::string& pboPath, const std::string& entry)
{
    if (gModel) { pf_model_free(gModel); gModel = nullptr; }
    std::vector<char> buf;
    if (!ReadPboEntry(pboPath, Basename(entry), buf))
        return ModelResult(false);
    const char* tmp = "/work/_obj.p3d";
    FILE* f = fopen(tmp, "wb");
    if (!f) return ModelResult(false);
    fwrite(buf.data(), 1, buf.size(), f);
    fclose(f);
    gModel = pf_model_load(tmp);
    return ModelResult(gModel != nullptr);
}
val SelectLod(int lod)
{
    val o = val::object();
    o.set("ok", false);
    if (!gModel) return o;
    int vc = pf_lod_vertex_count(gModel, lod), tc = pf_lod_face_count(gModel, lod);
    if (vc <= 0 || tc <= 0) return o;
    gPos.assign((size_t)vc * 3, 0); gNrm.assign((size_t)vc * 3, 0); gUv.assign((size_t)vc * 2, 0);
    gIdx.assign((size_t)tc * 3, 0); gTriMat.assign((size_t)tc, 0);
    pf_lod_get_vertices(gModel, lod, gPos.data());
    pf_lod_get_normals(gModel, lod, gNrm.data());
    pf_lod_get_uvs(gModel, lod, gUv.data());
    pf_lod_get_faces(gModel, lod, gIdx.data());
    pf_lod_get_face_materials(gModel, lod, gTriMat.data());
    o.set("ok", true);
    o.set("resolution", pf_model_lod_resolution(gModel, lod));
    o.set("vertexCount", vc);
    o.set("triCount", tc);
    int mc = pf_lod_material_count(gModel, lod);
    o.set("materialCount", mc);
    val mats = val::array();
    for (int m = 0; m < mc; ++m) { const char* t = pf_lod_material_texture(gModel, lod, m); mats.set(m, std::string(t ? t : "")); }
    o.set("materials", mats);
    return o;
}
val PosView() { return val(typed_memory_view(gPos.size(), gPos.data())); }
val NrmView() { return val(typed_memory_view(gNrm.size(), gNrm.data())); }
val UvView() { return val(typed_memory_view(gUv.size(), gUv.data())); }
val IdxView() { return val(typed_memory_view(gIdx.size(), gIdx.data())); }
val TriMatView() { return val(typed_memory_view(gTriMat.size(), gTriMat.data())); }

// ── textures (PAA) ──
val DecodeTextureFromPbo(const std::string& pboPath, const std::string& matPath)
{
    val o = val::object();
    std::string entry = Basename(matPath);
    std::vector<char> buf;
    if (entry.empty() || !ReadPboEntry(pboPath, entry, buf)) { o.set("ok", false); return o; }
    gTex = Poseidon::DecodePAABuffer(buf.data(), buf.size(), LooksPaa(entry));
    o.set("ok", gTex.valid()); o.set("width", gTex.width); o.set("height", gTex.height);
    return o;
}
val TexRgbaView() { return val(typed_memory_view(gTex.rgba.size(), gTex.rgba.data())); }
} // namespace

EMSCRIPTEN_BINDINGS(poseidon_world)
{
    // terrain + objects
    emscripten::function("loadWrp", &LoadWrp);
    emscripten::function("heightView", &HeightView);
    emscripten::function("objNameIdxView", &ObjNameIdxView);
    emscripten::function("objMatrixView", &ObjMatrixView);
    emscripten::function("objectClasses", &ObjectClasses);
    // models
    emscripten::function("loadP3DFromPbo", &LoadP3DFromPbo);
    emscripten::function("selectLod", &SelectLod);
    emscripten::function("posView", &PosView);
    emscripten::function("nrmView", &NrmView);
    emscripten::function("uvView", &UvView);
    emscripten::function("idxView", &IdxView);
    emscripten::function("triMatView", &TriMatView);
    // textures
    emscripten::function("decodeTextureFromPbo", &DecodeTextureFromPbo);
    emscripten::function("texRgbaView", &TexRgbaView);
}
