// WebAssembly bridge for reading real Arma: Cold War Assault game data.
//
// Phase 1.5 of the web port: prove the engine's binary-config (rapified
// CONFIG.BIN / ParamFile) parser and PBO archive reader run in WASM against the
// actual demo data. Still pure compute — files are delivered into Emscripten's
// in-memory filesystem (MEMFS) and read through the engine's normal POSIX file
// path (with NO_MMAP so the mmap branch is skipped).

#include <fstream>
#include <sstream>
#include <string>

#include <emscripten/bind.h>

#include <Poseidon/IO/ParamFile/ParamFile.hpp>
#include <Poseidon/IO/Streams/QBStream.hpp>

namespace
{
std::string ReadWholeFile(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Parse a rapified binary config (e.g. BIN/CONFIG.BIN) that JS has written into
// MEMFS at `memfsPath`. Returns a human-readable summary plus the config tree
// re-serialized to OFP's text config syntax (via ParamFile::Save).
std::string ParseConfigBin(const std::string& memfsPath)
{
    ParamFile pf;
    bool ok = pf.ParseBin(memfsPath.c_str());

    std::ostringstream out;
    out << "ParseBin(\"" << memfsPath << "\") -> " << (ok ? "OK" : "FAILED") << "\n";
    int n = pf.GetEntryCount();
    out << "top-level entries: " << n << "\n";

    // Name the first chunk of top-level entries (classes vs values).
    int shown = 0;
    for (int i = 0; i < n && shown < 40; ++i, ++shown)
    {
        const ParamEntry& e = pf.GetEntry(i);
        const char* nm = e.GetName();
        out << "  " << (e.IsClass() ? "class " : "value ") << (nm ? nm : "?") << "\n";
    }
    if (n > shown)
        out << "  ... (" << (n - shown) << " more)\n";

    // Re-serialize the parsed tree to text and read it back so the caller can
    // see the actual decoded config. Cap the returned dump so we don't ship
    // megabytes back to JS.
    const char* dumpPath = "/work/_config_dump.cpp";
    pf.Save(dumpPath);
    std::string dump = ReadWholeFile(dumpPath);
    out << "\n--- decoded config (" << dump.size() << " bytes, first 4 KB) ---\n";
    out << dump.substr(0, 4096);
    return out.str();
}

// Open a PBO archive written into MEMFS at `memfsPath` and list its entries.
std::string ListPbo(const std::string& memfsPath)
{
    std::ostringstream out;
    // QFBank::open() appends ".pbo" itself, so hand it the path without extension.
    std::string base = memfsPath;
    if (base.size() > 4 && base.compare(base.size() - 4, 4, ".pbo") == 0)
        base.resize(base.size() - 4);

    QFBank bank;
    bank.open(base.c_str());   // ForEach() triggers Load() internally

    struct Ctx
    {
        std::ostringstream* out;
        int count;
        long long bytes;
    } ctx{&out, 0, 0};

    out << "PBO: " << memfsPath << "\n";
    bank.ForEach(
        [](const FileInfoO& fi, const FileBankType*, void* c)
        {
            Ctx* ctx = static_cast<Ctx*>(c);
            if (ctx->count < 60)
                *ctx->out << "  " << fi.GetKey() << "  (" << fi.length << " bytes)\n";
            ctx->count++;
            ctx->bytes += fi.length;
        },
        &ctx);

    if (ctx.count > 60)
        out << "  ... (" << (ctx.count - 60) << " more)\n";
    out << "total entries: " << ctx.count << ", uncompressed bytes: " << ctx.bytes << "\n";
    return out.str();
}
} // namespace

EMSCRIPTEN_BINDINGS(poseidon_data)
{
    emscripten::function("parseConfigBin", &ParseConfigBin);
    emscripten::function("listPbo", &ListPbo);
}
