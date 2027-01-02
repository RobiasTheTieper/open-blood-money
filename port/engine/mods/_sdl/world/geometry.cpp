#include "reader.h"
#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/system/_sdl/pcdata/pcmaterialfx.h"

namespace World {
Blocks::Blocks(Bytes src, bool textures)
    : data(std::move(src)), offset(at(data, textures ? 4 : 0)), total(at(data, textures ? 12 : 4)), tex(textures)
{
    check(offset >= 16 && offset <= data.size() && total <= (data.size() - offset) / 16 &&
            (!tex || offset + 16 * total == data.size()),
        "invalid handle directory");
}
Bytes Blocks::get(uint32 id) const
{
    check(id && id < total, "invalid installed asset handle");
    size_t k = offset + 16 * size_t(id);
    uint32 pos = at(data, k), size = at(data, k + 4);
    check(pos <= offset && size <= offset - pos, "invalid installed asset span");
    return slice(data, pos, size);
}
uint32 Blocks::add(const Bytes &bytes)
{
    uint32 id = total + records.size() / 16;
    tally(tex ? "texture handles" : "mesh handles", id, (tex ? MAX_TEXTURE_BLOCKS : MAX_PRIMS) - 1);
    check(id < (tex ? MAX_TEXTURE_BLOCKS : MAX_PRIMS),
        tex ? "too many textures" : "too many mesh batches. Use fewer materials or join small objects");
    size_t len = (bytes.size() + 15) & ~size_t(15);
    tally(tex ? "MiB of the texture buffer" : "MiB of the mesh buffer", (offset + spans.size() + len) >> 20, tex ? 448 : 256);
    check(offset + spans.size() + len <= (tex ? 448u : 256u) * 1024 * 1024, "scene buffer too large");
    records += word(offset + spans.size()) + word(len) + word(1) + word(0);
    spans += bytes;
    spans.resize((spans.size() + 15) & ~size_t(15));
    return id;
}
void Blocks::update(uint32 id, const Bytes &bytes)
{
    check(id >= total, "invalid block update");
    size_t k = size_t(id - total) * 16;
    check(at(records, k + 4) == ((bytes.size() + 15) & ~size_t(15)), "asset block changed size");
    spans.replace(at(records, k) - offset, bytes.size(), bytes);
}
void Blocks::replace(uint32 id, const Bytes &bytes)
{
    check(id && id < total, "invalid installed asset handle");
    size_t k = offset + 16 * size_t(id), len = (bytes.size() + 15) & ~size_t(15);
    put(data, k, uint32(offset + spans.size()));
    put(data, k + 4, uint32(len));
    spans += bytes;
    spans.resize((spans.size() + 15) & ~size_t(15));
}
void Blocks::finish(const Host &host, uint32 handle, const IdMap &relocate)
{
    uint32 n = total + records.size() / 16, size = offset + spans.size();
    Bytes header =
        tex ? word(handle) + word(size) + word(size + n * 16) + word(n) : word(size) + word(n) + word(size) + word(0);
    // A changed OCT prefix moves strip trees, including extended PC materials.
    if (!tex) {
        set<uint32> edits;
        for (uint32 i = 1; i < total; i++) {
            size_t k = offset + 16 * size_t(i);
            uint32 off = at(data, k), len = at(data, k + 4);
            if (off < 16 || off > offset || len < 72 || len > offset - off)
                continue;
            uint16 kind = half(data, off + 2);
            uint32 base = kind == 0 ? 72 : kind == 1 ? 144
                : kind == 6                          ? 96
                                                     : 0;
            if (!base)
                continue;
            // The PC's material terms or its draw order can follow the record.
            auto padded = [&](size_t more) { return uint32((base + more + 15) & ~size_t(15)); };
            if (len == padded(0) || (len == padded(sizeof(SPcDrawOrder)) && !data.compare(off + base, 4, "PORD")) ||
                (len == padded(sizeof(SPcMaterialExtension)) && !data.compare(off + base, 4, "PMFX")))
                edits.insert(off + 48);
        }
        for (uint32 k : edits) {
            auto found = relocate.find(at(data, k));
            if (found != relocate.end())
                put(data, k, found->second);
        }
    }
    // Splice pixels directly into the destination to avoid a second full TEX copy.
    auto out = host.allocate(tex ? "TEX" : "PRM", size + 16 * n);
    check(out, "scene buffer allocation failed");
    memcpy(out, header.data(), 16);
    memcpy(out + 16, data.data() + 16, offset - 16);
    memcpy(out + offset, spans.data(), spans.size());
    memcpy(out + size, data.data() + offset, 16 * total);
    memcpy(out + size + 16 * total, records.data(), records.size());
}

using Point = array<int32, 3>;
static Bytes packet(const vector<Point> &values, bool xyz)
{
    auto prev = values.front();
    Bytes bytes = word(prev[0]) + word(prev[1]) + word(prev[2]) + zeros(12) + word(xyz ? 0x05000002 : 0) +
        word(0x6d008000 | (values.size() << 16) | (values.size() + (xyz ? 3 : 4)));
    for (auto &v : values) {
        for (int k = 0; k < 3; k++) {
            int64 delta = int64(v[k]) - prev[k];
            check(delta >= -32768 && delta < 32768, "mesh delta overflow");
            bytes += u16(delta);
        }
        bytes += u16(0);
        prev = v;
    }
    if (!xyz)
        bytes += '\0';
    return align(std::move(bytes));
}
static Bytes shade(const vector<Lamp> &lamps, const Vertex &v, const Triangle &tri, const Mesh &mesh)
{
    Vec c = { 1, 1, 1 };
    if (!v.baked) {
        Vec n = cross(tri[1].pos - tri[0].pos, tri[2].pos - tri[0].pos);
        double sky = .46 + dot({ .08, .16, .04 }, n) / std::max(1e-8, length(n));
        c = { sky, sky, sky };
        for (auto &l : lamps) {
            Vec d = l.pos - v.pos - mesh.pivot;
            c = c + l.color * std::min(1., l.intensity * 100 / (10000 + dot(d, d)));
        }
    }
    auto &mat = *mesh.mat;
    Bytes result;
    for (int k = 0; k < 3; k++) {
        double diffuse = mat.color[k] * v.color[k];
        double light = mat.emissive ? sqrt(diffuse * c[k] * c[k] + mat.emission[k]) : sqrt(diffuse) * c[k];
        result += tag(int(std::max(0., std::min(255., 128 * light))));
    }
    return result + tag(int(128 * mat.alpha + .5));
}
// Walls keep a lamp's light in its own room and those it opens into.
vector<Lamp> Builder::lampsFor(const Mesh &mesh) const
{
    vector<Lamp> result;
    auto &rooms = scene.rooms;
    set<int> lit;
    for (int room : rooms.sets[mesh.rooms]) {
        lit.insert(room);
        for (auto &e : rooms.list[room].exits)
            lit.insert(e.room);
    }
    for (auto &l : scene.lamps) {
        if (!lit.count(l.room) && !lit.count(l.beside))
            continue;
        double distance = 0;
        for (int i = 0; i < 3; i++) {
            double d = std::max({ 0., mesh.box.lo[i] + mesh.pivot[i] - l.pos[i], l.pos[i] - mesh.box.hi[i] - mesh.pivot[i] });
            distance += d * d;
        }
        // Fainter than one step of an eight bit color.
        if (l.intensity * 100 / (10000 + distance) > .002)
            result.push_back(l);
    }
    return result;
}
uint32 Builder::meshPrim(const Mesh &mesh)
{
    auto lamps = lampsFor(mesh);
    Bytes vertices, colors, uvs, chunks;
    double uvScale = 1. / 2048;
    // Nobody sees the colors and texture coordinates of collision or of a
    // detailed surface's stand-in, so meshes of one size share them.
    bool plain = mesh.hidden || mesh.surface;
    for (auto &t : mesh.triangles)
        for (auto &v : t) {
            if (plain)
                continue;
            check(std::abs(v.u) < 1e6 && std::abs(v.v) < 1e6, "invalid texture coordinates");
            while (std::max(std::abs(v.u), std::abs(v.v)) / uvScale > 16000)
                uvScale *= 2;
        }
    size_t n = mesh.triangles.size();
    check(n && n <= 255 * 16, "invalid mesh size");
    for (size_t j = 0; j < n; j += 16) {
        size_t nr = std::min(size_t(16), n - j);
        Box box;
        for (size_t k = j; k < j + nr; k++)
            for (auto &v : mesh.triangles[k])
                box.add(v.pos);
        double scale = box.extent() / 16000;
        auto round = [](double v) {
            double x = floor(.5 + v);
            check(x >= -2147483648. && x <= 2147483647., "mesh coordinate overflow");
            return int32(x);
        };
        vector<Point> xyz, uv;
        // A strip runs clockwise seen from the front. Marks and debris only
        // go on the front, though everything else works from both sides.
        for (size_t k = j; k < j + nr; k++)
            for (int i : { 0, 2, 1 }) {
                auto &v = mesh.triangles[k][i];
                xyz.push_back({ round(v.pos[0] / scale), round(v.pos[1] / scale), round(v.pos[2] / scale) });
                uv.push_back(plain ? Point{} : Point{ round(v.u / uvScale), round(v.v / uvScale), 0 });
                colors += plain ? word(0x80808080) : shade(lamps, v, mesh.triangles[k], mesh);
            }
        Bytes p = packet(xyz, true), t = packet(uv, false);
        vertices += p;
        uvs += t;
        if (!stripCounts[nr])
            stripCounts[nr] = prim.add(Bytes(nr, 3));
        chunks += tag(p.size() / 16) + tag(t.size() / 16) + tag(nr) + tag(nr * 3) + word(stripCounts[nr]) + f32(scale) +
            floats(box.center()) + f32(length(box.radius()));
    }
    uint32 temp = prim.add(f32(1e38) + zeros(12) + f32(1e38) + zeros(12) + floats(mesh.box.hi) + floats(mesh.box.lo));
    if (mesh.surface)
        check(WorldSurfaceBind(temp, mesh.surface), "invalid surface binding");
    uint32 verts = prim.add(vertices), cols, tex, chunk = prim.add(chunks);
    if (plain) {
        auto &shared = plainStreams[n];
        if (!shared.first)
            shared = { prim.add(colors), prim.add(uvs) };
        cols = shared.first, tex = shared.second;
    } else {
        cols = prim.add(colors);
        tex = prim.add(uvs);
    }
    const Material &mat = *mesh.mat;
    uint32 draw = mesh.hidden ? 0x800010 : 0x810 | mat.draw;
    return prim.add(word(129) + u16(mat.id) + zeros(6) + word(255) + word(draw) + word(mesh.diffuse) + word(temp) +
        u16(n) + u16(n * 3) + word(verts) + word(cols) + zeros(8) + word(mesh.collision) + word(mesh.blocks) +
        word(tex) + word(chunk) + u16(0) + tag(mat.cutoff) + tag((n + 15) / 16) + f32(uvScale) + mat.effects);
}
using Items = vector<std::pair<uint32, Box> >;
// The engine's loose octree. A node at depth d has cells of 65536 >> d units,
// and an object goes to the deepest node whose cell is larger than it is.
static Bytes tree(const Items &items, const Box &box)
{
    struct Cell {
        array<int, 8> children = {};
        vector<size_t> items;
    };
    Vec center = box.center();
    double scale = 16000 / box.extent();
    vector<Cell> cells(1);
    vector<array<uint16, 6> > bounds(items.size());
    for (size_t k = 0; k < items.size(); k++) {
        auto &b = bounds[k];
        for (int i = 0; i < 6; i++) {
            double value = (i < 3 ? items[k].second.lo : items[k].second.hi)[i % 3];
            double q = floor(32768 + (value - center[i % 3]) * scale) + (i >= 3);
            check(q >= 0 && q < 65536, "invalid collision bounds");
            b[i] = q;
        }
        int size = 1 + std::max({ b[3] - b[0], b[4] - b[1], b[5] - b[2] }), at = 0;
        for (int depth = 1; depth <= 10 && size < 0x10000 >> depth; depth++) {
            int octant = 0;
            for (int i = 0; i < 3; i++)
                octant |= ((b[i] + b[i + 3] + 1) >> 1 >> (16 - depth) & 1) << i;
            if (!cells[at].children[octant]) {
                cells[at].children[octant] = cells.size();
                cells.emplace_back();
            }
            at = cells[at].children[octant];
        }
        cells[at].items.push_back(k);
    }
    // Siblings are neighbours, each family follows its parent's, and objects
    // are stored in depth-first order.
    check(cells.size() < 65536 && items.size() < 65536, "too many static objects");
    vector<array<uint16, 3> > nodes(1);
    Bytes objects;
    auto place = [&](auto &self, int cell, size_t node) -> void {
        auto &c = cells[cell];
        tally("static objects in one place", c.items.size(), 4095);
        check(c.items.size() < 4096, "too many static objects in one place");
        nodes[node][0] |= c.items.size() << 3;
        nodes[node][2] = c.items.empty() ? 0 : objects.size() / 16;
        for (size_t k : c.items) {
            objects += word(items[k].first);
            for (uint16 q : bounds[k])
                objects += u16(q);
        }
        size_t first = nodes.size();
        for (int i = 0; i < 8; i++)
            if (c.children[i])
                nodes.push_back({ uint16(i), 0, 0 });
        if (nodes.size() == first)
            return;
        nodes[node][1] = first;
        nodes.back()[0] |= 0x8000;
        for (int i = 0, k = first; i < 8; i++)
            if (c.children[i])
                self(self, c.children[i], k++);
    };
    place(place, 0, 0);
    Bytes head = floats(center) + f32(scale);
    for (auto &n : nodes)
        head += u16(n[0]) + u16(n[1]) + u16(n[2]);
    head.resize(((head.size() + 4 + 15) & ~size_t(15)) - 4);
    return word(head.size() + 4) + head + objects;
}
// RMC and RMI: an index of boxes, each naming its room.
static Bytes spatial(const vector<std::pair<Node *, Box> > &boxes, const Box &frame)
{
    Items items;
    Bytes records;
    for (auto &b : boxes) {
        items.push_back({ uint32(records.size()), b.second });
        records += word(1) + identity() + floats(b.second.center()) + zeros(12) + floats(b.second.radius()) +
            word(b.first->ref) + word(0);
    }
    Bytes result = tree(items, frame);
    for (size_t k = at(result, 0); k < result.size(); k += 16)
        put(result, k, uint32(at(result, k) + result.size()));
    return result + records;
}
void Builder::physics(Node *root, const IdMap &remap)
{
    Bytes oct = resource(host, "OCT");
    size_t offset = 16;
    map<Node *, array<Bytes, 5> > slots;
    for (auto n : lib.oldStatic)
        for (auto &tree : slots[n]) {
            uint32 len = at(oct, offset);
            if (len) {
                tree = slice(oct, offset + 32, len);
                offset += 32 + len;
            } else
                offset += 16;
        }
    slots[root] = std::move(slots[lib.root]);
    // Everything a room holds, so a query that misses it can skip the room.
    auto &list = scene.rooms.list;
    Box box = scene.limits;
    for (auto &r : list)
        for (auto &b : r.boxes) {
            box.add(b.lo);
            box.add(b.hi);
        }
    box = { box.lo - Vec{ 50, 100, 50 }, box.hi + Vec{ 50, 200, 50 } };
    map<Node *, int> homes;
    vector<Items> contents(list.size());
    for (size_t i = 0; i < list.size(); i++) {
        homes[list[i].node] = i;
        for (auto &b : scene.rooms.extents(i)) {
            list[i].bounds.add(b.lo);
            list[i].bounds.add(b.hi);
        }
    }
    for (auto &m : scene.meshes) {
        // A panel can move, so look for it anywhere. The sky is everywhere.
        Box b = m.moving.empty() && !m.sky ? m.box : box;
        int home = scene.rooms.sets[m.rooms][0];
        contents[home].push_back({ m.node->ref, b });
        list[home].bounds.add(b.lo);
        list[home].bounds.add(b.hi);
    }
    list[0].bounds = box;
    map<Node *, const Storey *> pages;
    vector<Mesh *> meshes;
    for (auto &m : scene.meshes)
        meshes.push_back(&m);
    for (auto &p : scene.panes)
        for (auto &m : p.second.pieces)
            meshes.push_back(&m);
    for (auto &s : scene.storeys) {
        pages[s.node] = &s;
        for (auto &m : s.meshes)
            meshes.push_back(&m);
    }
    vector<Node *> ordered;
    containers(root, ordered);
    Bytes prefix = oct.substr(0, 16);
    for (auto n : ordered)
        for (int j = 0; j < 5; j++) {
            Bytes tree;
            auto home = homes.find(n);
            if (home != homes.end()) {
                auto &r = list[home->second];
                Items items;
                if (j == 0)
                    items = contents[home->second];
                if (j == 1)
                    for (auto l : r.lights)
                        items.push_back({ l->ref, r.bounds });
                if (j == 4)
                    for (size_t i = 1; i < list.size(); i++)
                        if (list[i].parent == home->second)
                            items.push_back({ list[i].node->ref, list[i].bounds });
                if (!items.empty())
                    tree = World::tree(items, home->second ? grown(r.bounds, 1) : box);
            } else if (pages.count(n)) {
                Items items;
                Box bounds;
                for (auto &m : pages.at(n)->meshes) {
                    items.push_back({ m.node->ref, m.box });
                    bounds.add(m.box.lo);
                    bounds.add(m.box.hi);
                }
                if (j == 0)
                    tree = World::tree(items, grown(bounds, 1));
            } else {
                const Bytes &orig = slots[n][j];
                if (!orig.empty()) {
                    Bytes entries;
                    for (size_t k = at(orig, 0); k + 16 <= orig.size(); k += 16) {
                        auto it = remap.find(at(orig, k));
                        if (it != remap.end())
                            entries += word(it->second) + orig.substr(k + 4, 12);
                    }
                    check(entries.size() / 16 < 4096, "too many static objects");
                    if (!entries.empty())
                        tree = word(32) + slice(orig, 4, 16) + u16(entries.size() / 2) + zeros(10) + entries;
                }
                if (n == root && j == 4)
                    tree = World::tree({ { list[0].node->ref, box } }, box);
            }
            prefix += tree.empty() ? zeros(16)
                                   : word(tree.size()) + tree.substr(16, 4) + tree.substr(4, 12) + zeros(12) + tree;
        }
    size_t first = offset;
    IdMap relocate;
    while (at(oct, offset) != 0xffffffff) {
        uint32 len = at(oct, offset);
        check(len >= 32 && len <= oct.size() - offset, "invalid collision record");
        relocate[offset + 5] = prefix.size() + (offset - first) + 5;
        offset += len;
    }
    prefix += oct.substr(first, offset - first);
    Bytes strips;
    uint32 stripBase = oct.size() - offset - 4;
    int index = 0;
    for (auto entry : meshes) {
        auto &mesh = *entry;
        if (index++ % 16 == 0)
            report(host, 90 + 5 * (index - 1) / meshes.size());
        if (mesh.solid) {
            mesh.collision = prefix.size() + 5;
            Items items;
            for (auto &tri : mesh.triangles) {
                Box b;
                for (auto &v : tri)
                    b.add(v.pos);
                items.push_back({ stripBase, b });
                stripBase += 8;
            }
            Bytes tree = World::tree(items, mesh.box);
            prefix += word(tree.size() + 32) + word(0) + tree.substr(4, 16) + zeros(8) + tree;
        }
        uint32 handle = mesh.like ? at(mesh.like->node->record, 12) : meshPrim(mesh);
        put(mesh.node->record, 12, handle);
        mesh.node->props = lib.common(mesh.pivot, 0, handle) + flag(false) + endObject();
        if (mesh.solid)
            for (size_t i = 0; i < mesh.triangles.size(); i++)
                strips += word(((i / 16) << 24) | ((i % 16 * 3) << 16) | 3) + word(handle);
    }
    supply(host, "OCT", prefix + oct.substr(offset) + strips);
    prim.finish(host, 0, relocate);
    vector<std::pair<Node *, Box> > reach, volumes;
    for (size_t i = list.size(); i-- > 0;) {
        reach.push_back({ list[i].node, list[i].bounds });
        for (auto &b : i ? scene.rooms.extents(i) : vector<Box>{ box })
            volumes.push_back({ list[i].node, b });
    }
    supply(host, "RMC", spatial(reach, grown(box, 1)));
    supply(host, "RMI", spatial(volumes, grown(box, 1)));
}
} // namespace World
