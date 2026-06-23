// WebAssembly bridge for decoding real Arma: Cold War Assault textures.
//
// Phase 3 texture-pipeline proof: the engine's actual PAA/PAC decoder
// (Graphics/Textures/PAADecoder — DXT1/3/5 + ARGB formats -> RGBA8888) compiled
// to WASM, fed a real .paa pulled straight out of a demo PBO via the engine's
// own bank reader. JS then uploads the RGBA to a WebGL2 texture. This de-risks
// the biggest HIGH-severity graphics blocker (PAA/S3TC texture path) without a
// CPU/GPU S3TC dependency — the decode is on the CPU, the upload is plain RGBA8.

#include <cstdint>
#include <string>
#include <vector>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <Poseidon/Graphics/Textures/PAADecoder.hpp>
#include <Poseidon/IO/Streams/QBStream.hpp>

using emscripten::typed_memory_view;
using emscripten::val;

namespace
{
// Persisted across calls so texView() can hand JS a zero-copy view into the
// decoded pixels (JS uploads to GL before the next decode overwrites it).
Poseidon::DecodedImage gImg;

bool LooksLikePaa(const std::string& name)
{
    if (name.size() < 4)
        return false;
    std::string ext = name.substr(name.size() - 4);
    for (char& c : ext)
        c = (char)tolower((unsigned char)c);
    return ext == ".paa" || ext == ".pac";
}

val Result(bool ok)
{
    val o = val::object();
    o.set("ok", ok && gImg.valid());
    o.set("width", gImg.width);
    o.set("height", gImg.height);
    o.set("bytes", (int)gImg.rgba.size());
    return o;
}

// Open a PBO (in MEMFS) with the engine's bank reader, extract one entry's bytes,
// and decode it to RGBA8888. pboPath may include or omit the ".pbo" suffix.
val DecodePaaFromPbo(const std::string& pboPath, const std::string& entry)
{
    std::string base = pboPath;
    if (base.size() > 4 && base.compare(base.size() - 4, 4, ".pbo") == 0)
        base.resize(base.size() - 4);

    QFBank bank;
    if (!bank.open(base.c_str()) || !bank.Load() || !bank.FileExists(entry.c_str()))
    {
        gImg = {};
        return Result(false);
    }

    QIFStreamB in;
    in.open(bank, entry.c_str()); // open + preload (decompresses) the entry
    int n = in.rest();            // freshly opened at pos 0, so rest() == full entry size
    if (in.fail() || n <= 0)
    {
        gImg = {};
        return Result(false);
    }

    std::vector<uint8_t> buf((size_t)n);
    in.read(buf.data(), n);
    if (in.fail())
    {
        gImg = {};
        return Result(false);
    }
    gImg = Poseidon::DecodePAABuffer(buf.data(), (size_t)n, LooksLikePaa(entry));
    return Result(true);
}

// Decode a standalone .paa/.pac that JS wrote into MEMFS.
val DecodePaaFile(const std::string& memfsPath)
{
    gImg = Poseidon::DecodePAAFile(memfsPath);
    return Result(true);
}

// Zero-copy view of the most recently decoded RGBA8888 pixels.
val TexView()
{
    return val(typed_memory_view(gImg.rgba.size(), gImg.rgba.data()));
}
} // namespace

EMSCRIPTEN_BINDINGS(poseidon_texture)
{
    emscripten::function("decodePaaFromPbo", &DecodePaaFromPbo);
    emscripten::function("decodePaaFile", &DecodePaaFile);
    emscripten::function("texView", &TexView);
}
