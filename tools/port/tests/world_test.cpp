#include "engine/mods/_sdl/world/reader.h"
#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/drawing/old/_sdl/drawlistsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
#include <cstdio>

// Preparation is CPU-only. No render device or draw list is needed.
uint8 ShaderIndexSDL(const char *) {
    return 0;
}
uint32 DrawListAddUniforms(SDrawListSDL *, const SDrawUniformsSDL *, const SFragmentUniformsSDL *) {
    return 0;
}
bool DrawListAddMesh(SDrawListSDL *, const SDrawStateSDL *, SDL_GPUTexture *, uint32, uint32, uint32, SDL_GPUBuffer *,
    SDL_GPUBuffer *, bool, uint32, uint32, uint32) {
    return false;
}
void DrawListSetExtraTextures(SDrawListSDL *, uint32, SDL_GPUTexture *const *, const uint32 *) {
}
using namespace World;
SDL_GPUTexture *GpuCreateTexture2D(SDL_GPUDevice *, uint32, uint32, uint32) {
    return nullptr;
}
SDL_GPUTransferBuffer *GpuCreateUploadBuffer(SDL_GPUDevice *, const void *, uint32) {
    return nullptr;
}
void GpuUploadTextureLevel(SDL_GPUCopyPass *, SDL_GPUTransferBuffer *, uint32, SDL_GPUTexture *, uint32, uint32, uint32,
    uint32, uint32, uint32) {
}

namespace {
Bytes output;
uint8 *allocate(const char *, size_t n) {
    output.resize(n);
    return reinterpret_cast<uint8 *>(&output[0]);
}
Host host = { nullptr, allocate, nullptr, [](int) { return true; } };

void collision() {
    // The OCT prefix changes when a room is inserted. Relocate all three
    // strip kinds and their PC material variants, leaving unrelated data alone.
    Bytes data = zeros(16), directory = zeros(16);
    IdMap expected;
    auto record = [&](int kind, int base, const char *suffix, uint32 id, uint32 result) {
        Bytes bytes = u16(129) + u16(kind) + zeros(44) + word(id) + zeros(base - 52);
        if (suffix)
            bytes += string(suffix) + zeros(316);
        bytes = align(bytes);
        directory += word(data.size()) + word(bytes.size()) + word(1) + word(0);
        expected[data.size() + 48] = result;
        data += bytes;
    };
    for (int kind : { 0, 1, 6 }) {
        int base = kind == 0 ? 72 : kind == 1 ? 144
                                              : 96;
        record(kind, base, nullptr, 101, 53);
        record(kind, base, "PMFX", 101, 53);
        record(kind, base, "DATA", 101, 101);
        record(kind, base, nullptr, 0, 0);
    }
    record(3, 72, nullptr, 101, 101);
    put(data, 0, uint32(data.size()));
    put(data, 4, uint32(directory.size() / 16));
    Blocks blocks(data + directory, false);
    blocks.finish(host, 0, { { 101, 53 } });
    for (auto &entry : expected)
        check(at(output, entry.first) == entry.second, "bad collision tree");
}

// A minimal installed library: one empty character group, an empty texture
// list and no static collision trees. Exercise the full archive round trip.
map<string, Bytes> source, built;
void buildScene(SModJson *doc, const uint8 *bin, size_t size) {
    Bytes bank = zeros(176);
    put(bank, 0, 80u);
    put(bank, 16, 172u);
    put(bank, 24, 152u);
    put(bank, 60, 2u);
    put(bank, 80, 1u);
    put(bank, 84, 96u / 4);
    put(bank, 96 + 20, 0x100001u);
    source["GMS"] = bank;
    source["BUF"] = align(string("M01/M01_CHARACTERS.zip") + tag(0));
    Bytes empty = tag(2) + endObject() + count(0);
    source["PRP"] = zeros(31) + word(2) + count(0) + empty + count(1) + empty + count(0);
    source["PRM"] = word(16) + word(1) + zeros(24);
    source["TEX"] = word(1) + word(32) + word(64) + word(2) + zeros(32) + word(16) + word(16) + word(1) + word(0);
    source["OCT"] = zeros(96) + word(0xffffffff);
    Host fixture = { [](const char *name, const char *, size_t *length) {
                        const auto &data = source.at(name);
                        *length = data.size();
                        auto copy = static_cast<uint8 *>(SDL_malloc(*length));
                        if (copy)
                            SDL_memcpy(copy, data.data(), *length);
                        return copy;
                    },
        [](const char *name, size_t n) {
            auto &buffer = built[name];
            buffer.resize(n);
            return reinterpret_cast<uint8 *>(&buffer[0]);
        },
        nullptr, host.progress };
    if (!Build(fixture, doc, bin, size))
        throw string(SDL_GetError());
    for (auto key : { "PRM", "TEX", "GMS", "BUF", "PRP", "RMI", "RMC", "SGP", "OCT" })
        check(!built.at(key).empty(), "missing output buffer");
    const auto &gms = built.at("GMS");
    check(at(gms, 0) == gms.size() - 9 && byte(gms, 8) == 1, "invalid GMS header");
    check(built.at("RMI") == built.at("RMC"), "inconsistent spatial trees");
    source["GMS"] = gms.substr(9);
    source["BUF"] = built.at("BUF");
    source["PRP"] = built.at("PRP");
    Library roundTrip(fixture);
    check(roundTrip.find("ROOT\\World\\Mesh1")->type == 0x200002, "missing serialized geometry");
    built.clear();
    fixture.progress = [](int percent) { return percent < 55; };
    check(!Build(fixture, doc, bin, size) && built.empty(), "ignored cancellation");
}
void model() {
    const char *json = R"({
 "scenes":[{"nodes":[0,1]}],"nodes":[{"name":"start","translation":[2,0,0]},{"mesh":0}],
 "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1}}]}],
 "bufferViews":[{"buffer":0,"byteLength":72}],
 "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
 {"bufferView":0,"byteOffset":36,"componentType":5126,"count":3,"type":"VEC3"}]})";
    float data[] = { 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0 };
    std::unique_ptr<SModJson, decltype(&ModJsonFree)> root(ModJsonParse(json, strlen(json)), ModJsonFree);
    check(bool(root), "fixture parse");
    buildScene(root.get(), reinterpret_cast<uint8 *>(data), sizeof data);
    Json doc{ root.get() };
    Scene a, b;
    auto load = [&](Scene &s, size_t size) { loadModel(host, s, doc, reinterpret_cast<uint8 *>(data), size); };
    load(a, sizeof data);
    auto start = ModJsonGetMut(ModJsonGetMut(root.get(), "nodes")->ppItems[0], "translation");
    start->ppItems[0]->fValue = -3;
    load(b, sizeof data);
    check(a.objects.at("start").pos[0] == 200 && b.objects.at("start").pos[0] == -300, "shared marker");
    check(a.meshes.size() == 1 && b.meshes.size() == 1 && a.meshes[0].mat != b.meshes[0].mat, "shared mesh");
    check(a.limits.lo[0] == 0 && b.limits.hi[0] == 100, "shared bounds");
    bool rejected = false;
    try {
        Scene bad;
        load(bad, sizeof data - 1);
    } catch (const char *) {
        rejected = true;
    }
    check(rejected, "accepted truncated GLB view");
    auto extra = ModJsonNewObject();
    ModJsonObjectSet(extra, "obm_surfaces", ModJsonNewNumber(1));
    ModJsonObjectSet(root.get(), "extras", extra);
    auto mesh = ModJsonGetMut(root.get(), "nodes")->ppItems[1];
    auto flags = ModJsonNewObject();
    ModJsonObjectSet(flags, "obm_surface", ModJsonNewBool(true));
    ModJsonObjectSet(mesh, "extras", flags);
    Scene detailed;
    load(detailed, sizeof data);
    check(detailed.meshes.size() == 2 && detailed.meshes[0].hidden && detailed.meshes[1].surface,
        "missing surface proxy");
    WorldSurfacesClear();
}

Bytes stacked() {
    Scene s;
    s.objects["start"] = {};
    auto tile = [&](double x, double z, double h, double y) {
        Vec a = { x, h, z }, b = { x, h, z + 200 }, c = { x + 200, y, z + 200 }, d = { x + 200, y, z };
        s.walk.push_back({ a, b, c });
        s.walk.push_back({ a, c, d });
    };
    tile(0, 0, 0, 0);
    tile(200, 0, 0, 150);
    tile(400, 0, 150, 300);
    tile(600, 0, 300, 300);
    for (int i = 0; i < 4; i++)
        tile(i * 200, 200, 300, 300);
    tile(0, 0, 300, 300);
    Bytes result = navigation(s, host);
    check(half(result, 8) == 2 && half(result, 6) == 18, "unexpected floor partition");
    return result;
}
} // namespace
int main(int argc, char **argv) {
    try {
        collision();
        model();
        auto bytes = stacked();
        if (argc > 1)
            check(SDL_SaveFile(argv[1], bytes.data(), bytes.size()), "navigation output failed");
        return 0;
    } catch (const char *error) {
        fprintf(stderr, "%s\n", error);
    } catch (const string &error) {
        fprintf(stderr, "%s\n", error.c_str());
    }
    return 1;
}
