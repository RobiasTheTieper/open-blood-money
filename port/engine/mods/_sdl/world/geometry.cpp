#include "reader.h"
#include "engine/mods/_sdl/worldsurfaces.h"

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
    check(id < (tex ? 0xa000 : 0x9000), "too many scene blocks");
    size_t len = (bytes.size() + 15) & ~size_t(15);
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
            uint32 rounded = (base + 15) & ~15u;
            if (len == rounded || (len == rounded + 320 && !data.compare(off + base, 4, "PMFX")))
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
    return result + tag(128);
}
uint32 Builder::meshPrim(const Mesh &mesh)
{
    Bytes vertices, colors, uvs, chunks;
    double uvScale = 1. / 2048;
    for (auto &t : mesh.triangles)
        for (auto &v : t) {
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
        for (size_t k = j; k < j + nr; k++)
            for (auto &v : mesh.triangles[k]) {
                xyz.push_back({ round(v.pos[0] / scale), round(v.pos[1] / scale), round(v.pos[2] / scale) });
                uv.push_back({ round(v.u / uvScale), round(v.v / uvScale), 0 });
                colors += shade(scene.lamps, v, mesh.triangles[k], mesh);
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
    uint32 verts = prim.add(vertices), cols = prim.add(colors), tex = prim.add(uvs), chunk = prim.add(chunks);
    const Material &mat = *mesh.mat;
    uint32 draw = mesh.hidden ? 0x800010 : 0x810 | mat.draw;
    return prim.add(word(129) + u16(mat.id) + zeros(6) + word(255) + word(draw) + word(0xffffffff) + word(temp) +
        u16(n) + u16(n * 3) + word(verts) + word(cols) + zeros(8) + word(mesh.collision) + word(mesh.solid ? 0x72 : 0) +
        word(tex) + word(chunk) + u16(0) + tag(mat.cutoff) + tag((n + 15) / 16) + f32(uvScale) + mat.effects);
}
using Items = vector<std::pair<uint32, Box> >;
static Bytes leaf(const Items &items, const Box &box)
{
    Vec center = box.center();
    double scale = 16000 / box.extent();
    Bytes result = word(32) + floats(center) + f32(scale) + u16(items.size() << 3) + zeros(10);
    for (auto &item : items) {
        result += word(item.first);
        for (int i = 0; i < 6; i++) {
            double value = (i < 3 ? item.second.lo : item.second.hi)[i % 3];
            double q = floor(32768 + (value - center[i % 3]) * scale) + (i >= 3);
            check(q >= 0 && q < 65536, "invalid collision bounds");
            result += u16(q);
        }
    }
    return result;
}
void Builder::physics(Node *root, Node *room, const vector<Node *> &lights, const IdMap &remap)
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
    Box box = { scene.limits.lo - Vec{ 50, 100, 50 }, scene.limits.hi + Vec{ 50, 200, 50 } };
    vector<Node *> ordered;
    containers(root, ordered);
    Bytes prefix = oct.substr(0, 16);
    for (auto n : ordered)
        for (int j = 0; j < 5; j++) {
            Bytes tree;
            if (n == room) {
                Items items;
                if (j == 0)
                    for (auto &m : scene.meshes)
                        items.push_back({ m.node->ref, m.moving.empty() ? m.box : box });
                if (j == 1)
                    for (auto l : lights)
                        items.push_back({ l->ref, box });
                if (!items.empty())
                    tree = leaf(items, box);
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
                    tree = leaf({ { room->ref, box } }, box);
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
    for (auto &mesh : scene.meshes) {
        if (index++ % 16 == 0)
            report(host, 90 + 5 * (index - 1) / scene.meshes.size());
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
            Bytes tree = leaf(items, mesh.box);
            prefix += word(tree.size() + 32) + word(0) + tree.substr(4, 16) + zeros(8) + tree;
        }
        uint32 handle = meshPrim(mesh);
        put(mesh.node->record, 12, handle);
        mesh.node->props = lib.common(mesh.pivot, 0, handle) + flag(false) + endObject();
        if (mesh.solid)
            for (size_t i = 0; i < mesh.triangles.size(); i++)
                strips += word(((i / 16) << 24) | ((i % 16 * 3) << 16) | 3) + word(handle);
    }
    supply(host, "OCT", prefix + oct.substr(offset) + strips);
    prim.finish(host, 0, relocate);
    Bytes spatial = leaf({ { 48, box } }, box) + word(1) + identity() + floats(box.center()) + zeros(12) +
        floats(box.radius()) + word(room->ref) + word(0);
    supply(host, "RMI", spatial);
    supply(host, "RMC", spatial);
}
} // namespace World
