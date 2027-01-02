#include "engine/mods/_sdl/world/reader.h"
#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/system/_sdl/pcdata/pcmaterialfx.h"
#include "engine/drawing/old/_sdl/drawlistsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include <cstdio>
#include <cstdlib>
#include <new>

// The game's operator new belongs to the engine heap. Give this test its own
// as well, so memory that crosses between it and the host heap aborts here
// rather than corrupting a Windows build.
static const size_t HEAP_PREFIX = 32;
void *operator new(size_t size) {
    char *memory = static_cast<char *>(std::malloc(size + HEAP_PREFIX));
    if (!memory)
        throw std::bad_alloc();
    return memory + HEAP_PREFIX;
}
void operator delete(void *memory) noexcept {
    if (memory)
        std::free(static_cast<char *>(memory) - HEAP_PREFIX);
}
void operator delete(void *memory, size_t) noexcept {
    operator delete(memory);
}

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
SDL_GPUTexture *TextureCreateForImage(SDL_GPUDevice *, const STextureImageSDL &) {
    return nullptr;
}
SDL_GPUTransferBuffer *GpuCreateUploadBuffer(SDL_GPUDevice *, const void *, uint32) {
    return nullptr;
}
void TextureUploadLevels(SDL_GPUCopyPass *, SDL_GPUTransferBuffer *, uint32, SDL_GPUTexture *, const STextureImageSDL &) {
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
    // strip kinds, with the PC's material terms or draw order after them or not,
    // leaving unrelated data alone.
    Bytes data = zeros(16), directory = zeros(16);
    IdMap expected;
    auto record = [&](int kind, int base, const char *suffix, size_t length, uint32 id, uint32 result) {
        Bytes bytes = u16(129) + u16(kind) + zeros(44) + word(id) + zeros(base - 52);
        if (suffix)
            bytes += string(suffix) + zeros(length - 4);
        bytes = align(bytes);
        directory += word(data.size()) + word(bytes.size()) + word(1) + word(0);
        expected[data.size() + 48] = result;
        data += bytes;
    };
    for (int kind : { 0, 1, 6 }) {
        int base = kind == 0 ? 72 : kind == 1 ? 144
                                              : 96;
        record(kind, base, nullptr, 0, 101, 53);
        record(kind, base, "PMFX", sizeof(SPcMaterialExtension), 101, 53);
        record(kind, base, "PORD", sizeof(SPcDrawOrder), 101, 53);
        record(kind, base, "DATA", sizeof(SPcMaterialExtension), 101, 101);
        record(kind, base, nullptr, 0, 0, 0);
    }
    record(3, 72, nullptr, 0, 101, 101);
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

// A row of three rooms, 400 cm each, with 20 cm walls: Hall, a doorway, Office,
// a window, Yard. A closet lies inside the hall.
void rooms() {
    Rooms r;
    auto box = [](Vec lo, Vec hi) {
        Box b;
        b.add(lo);
        b.add(hi);
        return b;
    };
    // A rectangle across the x axis.
    auto wall = [&](double x, double y0, double y1, double z0, double z1, int kind) {
        Vec a = { x, y0, z0 }, b = { x, y1, z0 }, c = { x, y1, z1 }, d = { x, y0, z1 };
        r.cover({ a, b, c }, kind);
        r.cover({ a, c, d }, kind);
    };
    r.add("Hall", box({ 0, 0, 0 }, { 400, 300, 400 }));
    r.add("Office", box({ 420, 0, 0 }, { 820, 300, 400 }));
    r.add("Yard", box({ 840, 0, 0 }, { 1240, 300, 400 }));
    r.add("Closet", box({ 0, 0, 0 }, { 100, 300, 100 }));
    r.arrange();
    auto named = [&](const Vec &p) { return r.list[r.at(p)].name; };
    check(named({ 200, 100, 200 }) == "Hall" && named({ 50, 100, 50 }) == "Closet" && named({ 1000, 100, 200 }) == "Yard" && named({ 200, 900, 200 }) == "World",
        "wrong room at a point");
    int hall = r.at({ 200, 100, 200 }), office = r.at({ 600, 100, 200 }), yard = r.at({ 1000, 100, 200 });
    // Both faces of a wall, a wall face behind its volume, a threshold and the
    // outside of the building.
    check(r.before({ 400, 100, 300 }, { -1, 0, 0 }) == hall && r.before({ 420, 100, 300 }, { 1, 0, 0 }) == office && r.before({ 412, 100, 300 }, { -1, 0, 0 }) == hall && r.before({ 405, 0, 200 }, { 0, 1, 0 }) == hall && r.before({ 415, 0, 200 }, { 0, 1, 0 }) == office && r.before({ -20, 100, 200 }, { -1, 0, 0 }) == 0,
        "wrong room in front of a surface");
    // Both faces of each wall. The doorway is 100 cm wide and 200 cm high, the
    // window 200 by 100.
    for (double x : { 400., 420. }) {
        wall(x, 0, 300, 0, 150, COVER_WALL);
        wall(x, 0, 300, 250, 400, COVER_WALL);
        wall(x, 200, 300, 150, 250, COVER_WALL);
    }
    for (double x : { 820., 840. }) {
        wall(x, 0, 300, 0, 100, COVER_WALL);
        wall(x, 0, 300, 300, 400, COVER_WALL);
        wall(x, 0, 100, 100, 300, COVER_WALL);
        wall(x, 200, 300, 100, 300, COVER_WALL);
    }
    wall(830, 100, 200, 100, 300, COVER_GLASS);
    r.open();
    auto between = [&](int from, int to) {
        const Exit *found = nullptr;
        for (auto &e : r.list[from].exits)
            if (e.room == to) {
                check(!found, "a doorway was split");
                found = &e;
                auto &back = r.list[to].exits.at(e.back);
                check(back.room == from && r.list[from].exits.at(back.back).room == to, "one-way opening");
            }
        return found;
    };
    const Exit *door = between(hall, office), *window = between(office, yard);
    check(door && window && !between(hall, yard), "missing opening");
    check(!door->glass && window->glass, "wrong kind of opening");
    Box hole;
    for (auto &corner : door->corners)
        hole.add(corner);
    check(hole.lo[2] <= 150 && hole.lo[2] > 100 && hole.hi[2] >= 250 && hole.hi[2] < 300 && hole.hi[1] >= 200 && hole.hi[1] < 250,
        "opening does not fit the doorway");
    // The doorway itself belongs to both rooms.
    check(!r.list[hall].gaps.empty() && !r.list[office].gaps.empty(), "nobody can stand in the doorway");
    // Scenery is drawn with every room it touches.
    auto &table = r.sets.at(r.around(box({ 500, 0, 100 }, { 600, 80, 200 })));
    check(table == RoomSet{ office }, "furniture in the wrong room");
    auto &frame = r.sets.at(r.around(box({ 395, 0, 140 }, { 425, 210, 260 })));
    check(frame.size() == 2, "door frame missing from a room");
    // Header, openings, then the pairs of openings that share a room.
    vector<int> order;
    for (size_t i = 0; i < r.list.size(); i++)
        order.push_back(i);
    Bytes graph = r.soundGraph(order, {});
    size_t openings = 0;
    for (auto &room : r.list)
        openings += room.exits.size();
    check(at(graph, 0) == openings / 2 && at(graph, 8) == r.list.size(), "bad sound graph");

    // Two rooms behind a solid wall connect only through an authored portal.
    for (bool authored : { false, true }) {
        Rooms sealed;
        sealed.add("A", box({ 0, 0, 0 }, { 400, 300, 400 }));
        sealed.add("B", box({ 400, 0, 0 }, { 800, 300, 400 }));
        if (authored)
            sealed.portals.push_back(box({ 400, 0, 150 }, { 400, 200, 250 }));
        sealed.arrange();
        sealed.cover({ Vec{ 400, 0, 0 }, Vec{ 400, 300, 0 }, Vec{ 400, 300, 400 } }, COVER_WALL);
        sealed.cover({ Vec{ 400, 0, 0 }, Vec{ 400, 300, 400 }, Vec{ 400, 0, 400 } }, COVER_WALL);
        sealed.open();
        int from = sealed.at({ 200, 100, 200 }), to = sealed.at({ 600, 100, 200 }), joined = 0;
        for (auto &e : sealed.list[from].exits)
            joined += e.room == to;
        check(joined == authored, "wrong opening in a sealed wall");
    }
}

struct Document {
    std::unique_ptr<SModJson, decltype(&ModJsonFree)> root;
    explicit Document(const char *text) : root(ModJsonParse(text, strlen(text)), ModJsonFree) {
        check(bool(root), "fixture parse");
    }
    Json json() const {
        return Json{ root.get() };
    }
};

// An office with a table, a doorway and a window, a room above it and a street
// in front.
struct House {
    Scene s;
    Material *mat;
    explicit House(double base = 0) {
        s.materials[MATERIAL_UNLIT];
        mat = &s.materials[0];
        s.meshes.emplace_back();
        s.meshes[0].mat = mat;
        s.meshes[0].solid = true;
        s.objects["start"] = {};
        room("Office", { 0, base, 0 }, { 400, base + 300, 400 });
        room("Attic", { 0, base + 320, 0 }, { 400, base + 620, 400 });
        s.rooms.arrange();
        flat(-600, 1000, -600, 1000, base);
        flat(0, 400, 0, 400, base + 320);
        flat(0, 400, 0, 400, base + 625);
        flat(100, 200, 100, 200, base + 75);
        // A wall 20 cm thick. The doorway is at z 50 to 150, the window at 250 to 350.
        for (double x : { 400., 420. })
            for (auto &part : { array<double, 4>{ 0, 50, 0, 300 }, { 50, 150, 210, 300 }, { 150, 250, 0, 300 },
                     { 250, 350, 0, 90 }, { 250, 350, 210, 300 }, { 350, 400, 0, 300 } })
                upright(x, part[0], part[1], base + part[2], base + part[3], x < 410);
        flat(400, 420, 250, 350, base + 90);
        // Low enough to stay below the cut.
        for (double x : { 0., -20. })
            upright(x, 0, 400, base, base + 100, x < -10);
        flat(-20, 0, 0, 400, base + 100);
        s.rooms.open();
    }
    void room(const char *name, Vec lo, Vec hi) {
        Box b;
        b.add(lo);
        b.add(hi);
        s.rooms.add(name, b);
    }
    void quad(const Vec &a, const Vec &b, const Vec &c, const Vec &d) {
        for (auto &t : { array<Vec, 3>{ a, b, c }, array<Vec, 3>{ a, c, d } }) {
            Triangle tri;
            for (int i = 0; i < 3; i++)
                tri[i].pos = t[i];
            s.meshes[0].add(tri);
            s.rooms.cover(t, COVER_WALL);
        }
    }
    void flat(double x0, double x1, double z0, double z1, double y) {
        quad({ x0, y, z0 }, { x0, y, z1 }, { x1, y, z1 }, { x1, y, z0 });
    }
    // Faces -x, or +x.
    void upright(double x, double z0, double z1, double y0, double y1, bool left) {
        Vec a = { x, y0, z0 }, b = { x, y0, z1 }, c = { x, y1, z1 }, d = { x, y1, z0 };
        left ? quad(a, b, c, d) : quad(d, c, b, a);
    }
    // What a page shows at a point: 0 ground, 1 floor, 2 furniture, 3 wall.
    int shown(const char *page, double x, double z) {
        for (auto &storey : s.storeys) {
            if (storey.name != page)
                continue;
            double top = -1;
            for (auto &mesh : storey.meshes)
                for (auto &t : mesh.triangles) {
                    auto side = [&](int i) {
                        auto &p = t[i].pos, &q = t[(i + 1) % 3].pos;
                        return (q[0] - p[0]) * (z - p[2]) - (x - p[0]) * (q[2] - p[2]);
                    };
                    if (side(0) >= 0 && side(1) >= 0 && side(2) >= 0)
                        throw "the map faces down";
                    if (side(0) <= 0 && side(1) <= 0 && side(2) <= 0)
                        top = std::max(top, (t[0].pos[1] - storey.base) / 40);
                }
            return int(floor(top + .5));
        }
        throw "missing map page";
    }
};
void plans() {
    House h;
    plan(h.s);
    check(h.s.storeys.size() == 2 && h.s.storeys[1].base == 320, "wrong storeys");
    auto on = [&](double x, double z) { return h.shown("Ground Floor", x, z); };
    check(on(800, 200) == 0 && on(300, 300) == 1 && on(150, 150) == 2, "wrong floor plan");
    check(on(401, 200) == 3 && on(410, 200) == 3 && on(419, 200) == 3, "a wall is not filled");
    check(on(410, 100) < 2, "a doorway is closed");
    check(on(410, 300) == 2 && on(-10, 200) == 2, "a sill or low wall is missing");
    check(h.shown("First Floor", 200, 200) == 1 && h.shown("First Floor", 800, 200) == -1, "wrong upper floor");

    // Names and heights by hand, and a cellar.
    House named;
    named.s.storeys = { { "Loft", 320, {}, nullptr }, { "Shop", 0, {}, nullptr } };
    plan(named.s);
    check(named.s.storeys.size() == 2 && named.s.storeys[0].name == "Shop" && named.shown("Loft", 200, 200) == 1,
        "wrong authored floors");
    House cellar(-320);
    plan(cellar.s);
    check(cellar.s.storeys[0].name == "Basement" && cellar.s.storeys[1].name == "Ground Floor", "wrong floor names");

    // A roof has a page when there is a way up.
    for (bool ramp : { false, true }) {
        House roof;
        auto walk = [&](double x0, double x1, double y0, double y1) {
            Vec a = { x0, y0, 0 }, b = { x0, y0, 400 }, c = { x1, y1, 400 }, d = { x1, y1, 0 };
            roof.s.walk.push_back({ a, b, c });
            roof.s.walk.push_back({ a, c, d });
        };
        walk(-600, 100, 0, 0);
        walk(500, 1100, 625, 625);
        if (ramp)
            walk(100, 500, 0, 625);
        plan(roof.s);
        check(roof.s.storeys.size() == (ramp ? 3 : 2) && (!ramp || roof.shown("Roof", 200, 200) == 0), "wrong roof page");
    }
}

void skies() {
    auto make = [](Scene &s, const char *text) {
        s.materials[MATERIAL_UNLIT];
        s.limits.add({ -1000, 0, -1000 });
        s.limits.add({ 1000, 500, 1000 });
        Document doc(text);
        sky(s, doc.json()["sky"]);
    };
    Scene plain, sunset, none;
    make(plain, "{}");
    check(plain.meshes.size() == 1 && plain.meshes[0].sky && !plain.meshes[0].solid && plain.horizon, "no default sky");
    check(plain.meshes[0].box.lo[1] < -10000 && plain.meshes[0].box.hi[1] > 10000, "the sky is too close");
    make(sunset, R"({"sky":{"horizon":[1,0.5,0]}})");
    check(sunset.horizon == 0xff8000, "wrong horizon");
    make(none, R"({"sky":false})");
    check(none.meshes.empty() && !none.horizon, "unwanted sky");
    try {
        Scene bad;
        make(bad, R"({"sky":{"zenith":[2,0,0]}})");
    } catch (const char *) {
        return;
    }
    throw "accepted a sky colour out of range";
}

// The pieces of a pane cover it exactly, on both sides.
void panes() {
    auto quad = [](Pane &pane, Vec a, Vec b, Vec c, Vec d) {
        Triangle s, t;
        s[0].pos = t[0].pos = a, s[1].pos = b, s[2].pos = t[1].pos = c, t[2].pos = d;
        s[1].u = s[2].u = t[1].u = s[2].v = t[1].v = t[2].v = 1;
        pane.triangles.push_back(s);
        pane.triangles.push_back(t);
    };
    for (int tilt : { 0, 100 }) {
        Pane pane;
        double z = 10, t = tilt;
        quad(pane, { 0, 0, z }, { 200, 0, z }, { 200, 120, z + t }, { 0, 120, z + t });
        quad(pane, { 200, 0, z - 2 }, { 0, 0, z - 2 }, { 0, 120, z + t - 2 }, { 200, 120, z + t - 2 });
        auto pieces = shatter(pane);
        check(pieces.size() >= 8 && pieces.size() <= 20, "wrong number of pieces");
        double sum = 0;
        for (auto &m : pieces)
            for (auto &tri : m.triangles) {
                sum += length(cross(tri[1].pos - tri[0].pos, tri[2].pos - tri[0].pos)) / 2;
                for (auto &v : tri) {
                    Vec at = v.pos + m.pivot;
                    check(at[0] > -1 && at[0] < 201 && at[1] > -1 && at[1] < 121, "a piece outside its pane");
                    check(fabs(v.u - at[0] / 200) < .01 && fabs(v.v - at[1] / 120) < .02, "a piece lost its picture");
                }
            }
        double whole = 2 * 200 * hypot(120, t);
        check(fabs(sum - whole) < whole * .002, "pieces overlap or leave gaps");
    }
    Pane speck;
    quad(speck, {}, {}, {}, {});
    try {
        shatter(speck);
    } catch (const char *) {
        return;
    }
    throw "broke something without a flat side";
}

// What a document says about glass, surfaces and the map's floors.
void document() {
    Document doc(R"({
 "scenes":[{"nodes":[0,1,2]}],"nodes":[{"name":"start"},{"mesh":0},{"name":"map_Cellar.001","translation":[0,-3,0]}],
 "materials":[{"name":"Pane","alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorFactor":[1,1,1,0.25]}}],
 "meshes":[{"primitives":[{"material":0,"attributes":{"POSITION":0}}]}],
 "bufferViews":[{"buffer":0,"byteLength":36}],
 "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}]})");
    float data[] = { 0, 0, 0, 0, 0, 1, 1, 0, 0 };
    Scene s;
    loadModel(host, s, doc.json(), reinterpret_cast<uint8 *>(data), sizeof data);
    check(s.meshes.size() == 1 && s.meshes[0].mat->alpha == .25, "opaque glass");
    check(s.storeys.size() == 1 && s.storeys[0].name == "Cellar" && s.storeys[0].base == -300, "map marker ignored");
    check(s.meshes[0].blocks == 0x62 && s.meshes[0].mat->surface == SURFACE_GLASS, "people cannot see through glass");
    // Sight is 16 and shots are 2.
    auto surfaces = [&](const char *node, const char *material) {
        string text = R"({"scenes":[{"nodes":[0,1]}],"nodes":[{"name":"start"},{"mesh":0,)" + string(node) + R"(}],"materials":[{"name":"Rug",)" + material +
            R"(}],"meshes":[{"primitives":[{"material":0,"attributes":{"POSITION":0}}]}],
 "bufferViews":[{"buffer":0,"byteLength":36}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}]})";
        Document doc(text.c_str());
        Scene s;
        loadModel(host, s, doc.json(), reinterpret_cast<uint8 *>(data), sizeof data);
        return std::make_pair(s.meshes.at(0).blocks, s.meshes.at(0).mat->surface);
    };
    using Pair = std::pair<uint32, uint32>;
    check(surfaces(R"("name":"rug")", R"("extras":{"surface":"fabric"})") == Pair(0x72, 2), "wrong surface");
    check(surfaces(R"("name":"hedge","extras":{"sight":true})", R"("alphaMode":"MASK")") == Pair(0x72, 0),
        "sight went through");
    check(surfaces(R"("name":"col_edge","extras":{"shots":false})", R"("alphaMode":"BLEND")") == Pair(0x70, 0),
        "an invisible wall stopped a shot");
    check(surfaces(R"("name":"rail","extras":{"sight":false})", R"("extras":{"surface":"metal"})") == Pair(0x62, 14),
        "a rail blocked sight");
    check(surfaces(R"("name":"nocol_leaf")", R"("extras":{})") == Pair(0, 0), "a leaf stopped something");
    try {
        surfaces(R"("name":"rug")", R"("extras":{"surface":"velvet"})");
    } catch (const char *) {
        return;
    }
    throw "accepted an unknown surface";
}

// A glossy door between two rooms reflects each of them on one side.
void reflections() {
    auto png = [](int w, int h) {
        SDL_Surface *image = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
        SDL_FillSurfaceRect(image, nullptr, 0xff808080);
        SDL_IOStream *stream = SDL_IOFromDynamicMem();
        check(image && SDL_SavePNG_IO(image, stream, false), "could not write a PNG");
        Bytes bytes(static_cast<char *>(SDL_GetPointerProperty(SDL_GetIOProperties(stream),
                        SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, nullptr)),
            size_t(SDL_GetIOSize(stream)));
        SDL_CloseIO(stream);
        SDL_DestroySurface(image);
        return bytes;
    };
    float data[] = { 0, 0, 0, 4, 3, 4, 0, 0, 0, 4.2f, 0, 0, 8.2f, 3, 4, 4.2f, 0, 0, // the rooms
        4.08f, 0, 1, 4.08f, 0, 2, 4.08f, 2, 1, 4.12f, 0, 1, 4.12f, 2, 1, 4.12f, 0, 2, // both sides of the door
        -1, 0, 0, -1, 0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0 };
    Host zoned = host;
    zoned.zone = [](const char *, const double *) { return true; };
    // How many surfaces the door becomes, or why the level is refused.
    auto load = [&](const Bytes &image, const string &probes, const char *rough = "0.2", int version = 1) {
        Bytes binary(reinterpret_cast<char *>(data), sizeof data);
        binary += image;
        string json = R"({"extras":{"obm_surfaces":)" + decimal(version) + probes + R"(},
 "scenes":[{"nodes":[0,1,2,3]}],"nodes":[{"name":"start","translation":[2,0,2]},{"name":"room_A","mesh":0},{"name":"room_B","mesh":1},
 {"mesh":2,"extras":{"obm_surface":true,"obm_mover":"00112233445566778899aabbccddeeff"}}],
 "materials":[{"pbrMetallicRoughness":{"metallicFactor":0,"roughnessFactor":)"
            + string(rough) + R"(}}],"textures":[{"source":0}],"images":[{"bufferView":1}],
 "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]},{"primitives":[{"attributes":{"POSITION":1}}]},
 {"primitives":[{"material":0,"attributes":{"POSITION":2,"NORMAL":3}}]}],
 "bufferViews":[{"buffer":0,"byteLength":216},{"buffer":0,"byteOffset":216,"byteLength":)"
            + decimal(image.size()) + R"(}],
 "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
 {"bufferView":0,"byteOffset":36,"componentType":5126,"count":3,"type":"VEC3"},
 {"bufferView":0,"byteOffset":72,"componentType":5126,"count":6,"type":"VEC3"},
 {"bufferView":0,"byteOffset":144,"componentType":5126,"count":6,"type":"VEC3"}]})";
        Document doc(json.c_str());
        Scene s;
        string result;
        try {
            loadModel(zoned, s, doc.json(), reinterpret_cast<const uint8 *>(binary.data()), binary.size());
            int surfaces = 0;
            for (auto &mesh : s.meshes)
                surfaces += mesh.surface != 0;
            result = decimal(surfaces);
        } catch (const char *error) {
            result = error;
        } catch (const string &error) {
            result = error;
        }
        WorldSurfacesClear();
        return result;
    };
    const string a = R"({"index":0,"centre":[2,1.6,2],"box":[[0,0,0],[4,3,4]]})",
                 b = R"({"index":0,"centre":[6,1.6,2],"box":[[4.2,0,0],[8.2,3,4]]})",
                 both = ",\"obm_probes\":[" + a + "," + b + "]";
    const Bytes good = png(96, 64);
    auto fails = [&](const Bytes &image, const string &probes, const char *text) {
        check(load(image, probes).find(text) != string::npos, "accepted a bad reflection probe");
    };
    check(load(good, "") == "1" && load(good, both) == "2", "a door does not reflect both rooms");
    check(load(good, both, "0.9") == "1" && load(good, both, "0.2", 0) == "0", "a probe changed something that does not use it");
    check(load(good, ",\"obm_probes\":[" + a + "]") == "2", "a room without a probe borrowed one");
    check(load(good, ",\"obm_probes\":[" + a + R"(,{"index":0,"centre":[2,1.6,-3]}])") == "2", "the outside needs no box");
    fails(png(64, 64), both, "half as many columns again");
    fails(png(48, 32), both, "half as many columns again");
    fails(png(144, 96), both, "half as many columns again");
    fails(good.substr(0, good.size() / 2), both, "PNG");
    fails(Bytes("not a picture"), both, "invalid or oversized");
    fails(good, R"(,"obm_probes":[{"index":0,"centre":[9,1,2],"box":[[0,0,0],[4,3,4]]}])", "outside its room");
    fails(good, R"(,"obm_probes":[{"index":0}])", "needs a centre");
    string many = ",\"obm_probes\":[" + a;
    for (int i = 0; i < 512; i++)
        many += "," + a;
    fails(good, many + "]", "too many reflection probes");
}

// A failed level names what is wrong with it.
void errors() {
    try {
        Subject outer("node", "wall_12"), inner("material", "Brick");
        check(false, "no colour");
    } catch (const char *text) {
        check(!strcmp(text, "no colour, material Brick, node wall_12"), "unhelpful error");
        check(!Subject::current(), "stale error context");
        return;
    }
    throw "a failed check went on";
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

// The scenes around a level are made of installed ones. Without those, and with
// files that are not what they should be, there is an error and no scene.
void front() {
    host.picture = [](const char *, size_t *) -> uint8 * { return nullptr; };
    host.text = [](const char *) -> const char * { return nullptr; };
    host.unit = [] { return 1.; };
    bool (*const scenes[])(const Host &) = { BuildBriefing, BuildDebriefing, BuildNewspaper };
    for (auto build : scenes) {
        host.read = [](const char *, const char *, size_t *) -> uint8 * { return nullptr; };
        SDL_ClearError();
        check(!build(host) && *SDL_GetError(), "a scene without the game's files");
        host.read = [](const char *, const char *, size_t *size) {
            *size = 64;
            return static_cast<uint8 *>(SDL_calloc(1, 64));
        };
        SDL_ClearError();
        check(!build(host) && *SDL_GetError(), "a scene from broken files");
    }
}
} // namespace
int main(int argc, char **argv) {
    try {
        collision();
        model();
        rooms();
        plans();
        skies();
        panes();
        document();
        reflections();
        errors();
        front();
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
