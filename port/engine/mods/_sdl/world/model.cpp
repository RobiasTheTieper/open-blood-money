#include "reader.h"
#include "engine/mods/_sdl/worldsurfaces.h"

namespace World {
string moverId(Json id)
{
    if (!id)
        return {};
    string s = id.str();
    check(s.size() == 32 && s.find_first_not_of("0123456789abcdefABCDEF") == string::npos, "invalid moving panel");
    return s;
}
namespace {
struct Matrix {
    Vec x = { 100, 0, 0 }, y = { 0, 100, 0 }, z = { 0, 0, -100 }, pos = {};
    Vec direction(Vec p) const { return x * p[0] + y * p[1] + z * p[2]; }
    Vec point(Vec p) const { return direction(p) + pos; }
    Matrix child(Json n) const
    {
        Json m = n["matrix"];
        if (m) {
            auto column = [&](int i) -> Vec {
                return { m.item(i).number(), m.item(i + 1).number(), m.item(i + 2).number() };
            };
            return { direction(column(0)), direction(column(4)), direction(column(8)), point(column(12)) };
        }
        Vec s = n["scale"].vec({ 1, 1, 1 });
        Json q = n["rotation"];
        Vec v = q.vec();
        double a = v[0], b = v[1], c = v[2], d = q ? q.item(3).number() : 1;
        return { direction(Vec{ 1 - 2 * (b * b + c * c), 2 * (a * b + c * d), 2 * (a * c - b * d) } * s[0]),
            direction(Vec{ 2 * (a * b - c * d), 1 - 2 * (a * a + c * c), 2 * (b * c + a * d) } * s[1]),
            direction(Vec{ 2 * (a * c + b * d), 2 * (b * c - a * d), 1 - 2 * (a * a + b * b) } * s[2]),
            point(n["translation"].vec()) };
    }
};
struct Accessor : WorldStream {
    uint32 count = 0;
    Vec xyz(uint32 i) const
    {
        check(i < count, "invalid vertex index");
        return { get(i, 0), get(i, 1), get(i, 2) };
    }
    Vec rgb(uint32 i) const
    {
        Vec v;
        for (int k = 0; k < 3; k++) {
            if (component == 4)
                v[k] = get(i, k);
            else {
                uint16 n = 0;
                memcpy(&n, data + size_t(i) * stride + k * component, component);
                v[k] = n / (component == 1 ? 255. : 65535.);
            }
            check(v[k] >= 0 && v[k] <= 1, "invalid vertex color");
        }
        return v;
    }
};
struct View {
    const uint8 *data;
    uint32 length, stride;
};
// A high-detail mesh, kept until the extent of the level is known.
struct Surface {
    Json source;
    string id, moving, pane;
    uint32 light;
    bool baked, blended;
    WorldPrimitive part;
};
struct Batch {
    uint32 nv = 0, ni = 0, maps[4] = {}, probe = 0;
    double props[16] = {};
    int rooms = 0;
    bool blended = false;
    string moving, pane;
    vector<WorldPrimitive> parts;
};
// What a room looks like from its centre. One without a box is for the outside.
struct Probe {
    uint32 id = 0;
    Box box;
    bool outside = false;
    double distance(Vec p) const
    {
        for (int i = 0; i < 3; i++)
            p[i] -= std::max(box.lo[i], std::min(box.hi[i], p[i]));
        // Outdoors, the general one is better than a box more than a metre away.
        return outside ? 100 : length(p);
    }
};
struct Reader {
    const Host &host;
    Scene &scene;
    Json doc;
    const uint8 *binary;
    size_t size;
    bool detailed;
    uint32 budget, total = 0, legacy = 0, volumes = 0;
    double sun = 0;
    double travel = 0; // how far up the current mesh rides in a lift
    set<uint32> seen, surveyed;
    IdMap images;
    vector<Surface> surfaces;
    deque<vector<uint32> > indices;
    vector<Batch> batches;
    map<int, vector<Probe> > probes; // by room
    Reader(const Host &h, Scene &s, Json g, const uint8 *b, size_t len)
        : host(h), scene(s), doc(g), binary(b), size(len), detailed(g["extras"]["obm_surfaces"].number() == 1),
          budget(detailed ? 12000000 : 1800000)
    {
    }
    View view(uint32 id)
    {
        Json v = doc["bufferViews"].item(id);
        uint32 off = v["byteOffset"] ? v["byteOffset"].index() : 0, len = v["byteLength"].index();
        check(v["buffer"].index() == 0 && len && off <= size && len <= size - off, "invalid buffer view");
        return { binary + off, len, v["byteStride"] ? v["byteStride"].index() : 0 };
    }
    // Validate every interleaved element, including the final one, before
    // exposing a stream to either the renderer or the collision builder.
    Accessor access(Json index, const string &kind, uint32 expected = 0)
    {
        if (!index)
            return {};
        Json a = doc["accessors"].item(index.index());
        View v = view(a["bufferView"].index());
        string type = a["type"].str();
        uint32 component = a["componentType"].index();
        bool color = kind == "COLOR", scalar = kind == "SCALAR";
        check(!a["sparse"] && (color ? (type == "VEC3" || type == "VEC4") : type == kind), "unsupported GLB accessor");
        uint32 unit = component == 5121 ? 1 : component == 5123 ? 2
                                                                : 4;
        if (scalar)
            check(component == 5121 || component == 5123 || component == 5125, "invalid index type");
        else
            check(component == 5126 || (color && unit < 4 && a["normalized"].boolean()), "invalid vertex type");
        uint32 width = unit * (scalar ? 1 : type == "VEC2" ? 2
                                      : type == "VEC3"     ? 3
                                                           : 4);
        uint32 stride = v.stride ? v.stride : width, off = a["byteOffset"] ? a["byteOffset"].index() : 0,
               count = a["count"].index();
        check(count && count <= budget && stride >= width && stride <= 252 &&
                uint64(off) + uint64(count - 1) * stride + width <= v.length,
            "accessor outside view");
        check(!expected || count == expected, "mismatched surface attributes");
        Accessor result;
        result.data = v.data + off;
        result.component = unit;
        result.stride = stride;
        result.count = count;
        return result;
    }
    Json texture(Json ref) { return doc["textures"].item(ref["index"].index()); }
    uint32 imageView(Json ref) { return doc["images"].item(texture(ref)["source"].index())["bufferView"].index(); }
    uint32 image(Json ref, uint32 use = WORLD_IMAGE_COLOR)
    {
        if (!ref)
            return 0;
        check(use == WORLD_IMAGE_LIGHT || ref["texCoord"].number() == 0, "world surfaces require UV0");
        uint32 key = imageView(ref);
        auto &id = images[key * 4 + use];
        if (!id) {
            auto data = view(key);
            id = WorldSurfaceImage(data.data, data.length, use);
            if (!id)
                throw string(SDL_GetError());
        }
        return id;
    }
    void reflections()
    {
        Json list = doc["extras"]["obm_probes"];
        for (size_t i = 0; detailed && i < list.size(); i++) {
            Json source = list.item(i), box = source["box"];
            check(bool(source["centre"]), "a reflection probe needs a centre");
            Vec centre = Matrix{}.point(source["centre"].vec());
            Probe p;
            p.outside = !box;
            if (box)
                for (int k : { 0, 1 })
                    p.box.add(Matrix{}.point(box.item(k).vec()));
            double bounds[] = { p.box.lo[0], p.box.lo[1], p.box.lo[2], p.box.hi[0], p.box.hi[1], p.box.hi[2] };
            auto data = view(imageView(source));
            p.id = WorldSurfaceProbe(data.data, data.length, &centre[0], box ? bounds : nullptr);
            if (!p.id)
                throw string(SDL_GetError());
            // It belongs to the room with this volume.
            int room = box ? scene.rooms.at(centre) : 0;
            for (size_t r = 1; box && r < scene.rooms.list.size(); r++)
                for (auto &b : scene.rooms.list[r].boxes)
                    if (length(b.lo - p.box.lo) + length(b.hi - p.box.hi) < 2)
                        room = r;
            probes[room].push_back(p);
        }
    }
    // The probe that shows what a triangle faces.
    uint32 probe(const array<Vec, 3> &t) const
    {
        Vec normal = cross(t[1] - t[0], t[2] - t[0]), middle = (t[0] + t[1] + t[2]) * (1 / 3.);
        double size = length(normal), least = 1e9;
        auto found = probes.find(scene.rooms.before(middle, normal * (size > 1e-9 ? 1 / size : 0)));
        uint32 id = 0;
        if (found != probes.end())
            for (auto &p : found->second)
                if (p.distance(middle) < least) {
                    least = p.distance(middle);
                    id = p.id;
                }
        return id;
    }
    // Matt finishes look the same without one.
    static bool reflects(Json source)
    {
        Json pbr = source["pbrMetallicRoughness"];
        return pbr["metallicRoughnessTexture"] || pbr["roughnessFactor"].number(1) < .75 || pbr["metallicFactor"].number(1) > 0 ||
            source["extensions"]["KHR_materials_clearcoat"]["clearcoatFactor"].number() > 0;
    }
    bool sameTexture(Json a, Json b)
    {
        if (!a || !b)
            return !a && !b;
        if (a["texCoord"].number() || b["texCoord"].number())
            return false;
        Json x = texture(a), y = texture(b);
        return x["source"].index() == y["source"].index() && x["sampler"].number(-1) == y["sampler"].number(-1);
    }
    // What a material is made of decides footsteps, bullet holes, debris and
    // the sound of things that hit it. 0 leaves an installed texture its own.
    static uint32 surfaceType(Json source, bool shown = true)
    {
        // In the order of the game's material database, which numbers from 1.
        static const char *const names[] = { "default", "fabric", "stone", "snow", "wood", "flesh", "water", "car",
            "concrete", "asphalt", "soil", "glass", "grass", "metal", "plastic", "plaster", "cardboard", "gravel",
            "ceramic" };
        static_assert(SDL_arraysize(names) == 19, "the database has 19 materials");
        Json type = source["extras"]["surface"];
        string name = type.str(shown && source["alphaMode"].str() == "BLEND" ? "glass" : "");
        if (!type && source["extras"]["obm_texture_source"])
            return 0;
        for (size_t i = 0; i < SDL_arraysize(names); i++)
            if (name == names[i])
                return i + 1;
        Subject subject("material", source["name"].str().c_str());
        check(name.empty(), "unknown surface type. Use default, fabric, stone, snow, wood, water, car, concrete, asphalt, "
                            "soil, glass, grass, metal, plastic, plaster, cardboard, gravel or ceramic");
        return 0;
    }
    Material *material(int key, Json source)
    {
        auto entry = scene.materials.emplace(key, Material{});
        auto &mat = entry.first->second;
        if (key <= MATERIAL_COLLISION) {
            mat.name = "collision";
            mat.surface = MATERIAL_COLLISION - key;
        }
        // Stand-ins for the high-detail surfaces, opaque and see-through.
        if (key == MATERIAL_SURFACE_BLENDED) {
            mat.draw = 0x300;
            mat.cutoff = 1;
        }
        if (!entry.second || key < 0)
            return &mat;
        mat.name = source["name"].str("material" + decimal(key));
        mat.surface = surfaceType(source);
        Subject subject("material", mat.name.c_str());
        Json pbr = source["pbrMetallicRoughness"], base = pbr["baseColorTexture"], extra = source["extras"];
        mat.color = pbr["baseColorFactor"].vec({ 1, 1, 1 });
        string alpha = source["alphaMode"].str();
        if (alpha == "MASK") {
            mat.draw = 1;
            mat.cutoff = std::max(1., std::min(255., 128 * source["alphaCutoff"].number(.5)));
        } else if (alpha == "BLEND") {
            // Blended without writing depth, sorted behind the opaque scenery.
            mat.draw = 0x300;
            mat.cutoff = 1;
            if (pbr["baseColorFactor"])
                mat.alpha = std::max(0., std::min(1., pbr["baseColorFactor"].item(3).number(1)));
        }
        if (source["emissiveFactor"] && sameTexture(base, source["emissiveTexture"])) {
            mat.emissive = true;
            mat.emission = source["emissiveFactor"].vec() *
                source["extensions"]["KHR_materials_emissive_strength"]["emissiveStrength"].number(1);
            for (auto &c : mat.emission)
                c = std::max(0., c);
        }
        if (extra["obm_texture_source"]) {
            mat.source = extra["obm_texture_source"].str();
            mat.texture = extra["obm_texture_id"].index();
            check(!mat.source.empty() && mat.texture && mat.texture < 65536, "invalid installed texture");
        } else if (base) {
            auto png = view(imageView(base));
            mat.png = png.data;
            mat.pngSize = png.length;
        }
        return &mat;
    }
    void queue(Json p, Json source, int key, const string &moving, const string &pane, const Matrix &m, Json extra, Accessor xyz,
        Accessor idx, Accessor uv, Accessor color)
    {
        Json atlas = extra["obm_lightmap"];
        Surface s;
        s.source = source;
        s.moving = moving;
        s.pane = pane;
        s.baked = extra["obm_baked_light"].boolean();
        scene.baked |= s.baked;
        s.light = image(atlas, WORLD_IMAGE_LIGHT);
        s.id = decimal(key) + ":" + moving + ":" + pane + (s.baked ? ":lit" : ":plain") + ":" + decimal(s.light);
        // Each pane is sorted against the others by its own distance.
        s.blended = source["alphaMode"].str() == "BLEND";
        if (s.blended)
            s.id += ":" + decimal(surfaces.size());
        auto &part = s.part;
        part = {};
        part.nv = xyz.count;
        part.ni = idx.data ? idx.count : xyz.count;
        part.pos = xyz;
        part.index = idx;
        part.uv = uv;
        part.color = color;
        part.normal = access(p["attributes"]["NORMAL"], "VEC3", part.nv);
        if (atlas)
            part.lightUV = access(
                p["attributes"][("TEXCOORD_" + decimal(atlas["texCoord"].index())).c_str()], "VEC2", part.nv);
        int i = 0;
        for (auto v : { m.x, m.y, m.z, m.pos })
            for (double a : v)
                part.transform[i++] = a;
        int kind = cover(source, moving, true);
        for (uint32 k = 0; k < part.ni; k += 3) {
            if (k % 98304 == 0)
                report(host, currentProgress);
            array<Vec, 3> t = corners(s, k);
            for (auto &v : t)
                extend(moving, v);
            if (kind)
                scene.rooms.cover(t, kind);
        }
        surfaces.push_back(s);
    }
    // Counter-clockwise seen from the front.
    static array<Vec, 3> corners(const Surface &s, uint32 k)
    {
        array<Vec, 3> t;
        const double *m = s.part.transform;
        for (int i = 0; i < 3; i++) {
            uint32 id = s.part.index.index(k + (3 - i) % 3);
            check(id < s.part.nv, "invalid surface index");
            for (int a = 0; a < 3; a++) {
                t[i][a] = m[9 + a];
                for (int j = 0; j < 3; j++)
                    t[i][a] += m[3 * j + a] * s.part.pos.get(id, j);
            }
        }
        return t;
    }
    void extend(const string &moving, const Vec &v)
    {
        // A lift cab belongs to every room it passes.
        for (auto &p : { v, v + Vec{ 0, travel, 0 } }) {
            scene.limits.add(p);
            if (!moving.empty())
                scene.movers[moving].add(p);
        }
        if (travel)
            scene.lifts.insert(moving);
    }
    // What a surface hides. Cut-out textures and see-through materials leave
    // an opening. Glass still keeps sound out.
    static int cover(Json source, const string &moving, bool solid)
    {
        string alpha = source["alphaMode"].str();
        if (alpha == "MASK" || alpha == "BLEND")
            return alpha == "BLEND" && solid && moving.empty() ? COVER_GLASS : 0;
        return moving.empty() ? COVER_WALL : COVER_DOOR;
    }
    // One batch per material, set of rooms, part of the level and reflection
    // probe, so scenery out of view costs nothing.
    void group()
    {
        double extent = std::max({ 1., scene.limits.hi[0] - scene.limits.lo[0], scene.limits.hi[2] - scene.limits.lo[2] });
        double cell = std::max(2400., extent / 6);
        map<string, size_t> groups;
        for (auto &s : surfaces) {
            map<array<int, 4>, vector<uint32> > parts;
            bool whole = !s.pane.empty() || !s.moving.empty(), mirrors = !probes.empty() && reflects(s.source);
            int rooms = s.pane.empty() ? 0 : scene.panes.at(s.pane).rooms;
            if (whole && !mirrors)
                parts[{ rooms, 0, 0, 0 }] = {};
            else
                for (uint32 k = 0; k < s.part.ni; k += 3) {
                    if (k % 98304 == 0)
                        report(host, currentProgress);
                    auto t = corners(s, k);
                    int id = mirrors ? probe(t) : 0;
                    Vec at = (t[0] + t[1] + t[2]) * (1 / 3.);
                    auto &list = whole ? parts[{ rooms, 0, 0, id }]
                                       : parts[{ scene.rooms.of(t), int(floor((at[0] - scene.limits.lo[0]) / cell)),
                                             int(floor((at[2] - scene.limits.lo[2]) / cell)), id }];
                    for (int i = 0; i < 3; i++)
                        list.push_back(s.part.index.index(k + i));
                }
            for (auto &entry : parts) {
                auto &at = entry.first;
                string id = s.id + ":" + decimal(at[0]) + ":" + decimal(at[1]) + ":" + decimal(at[2]) + ":" + decimal(at[3]);
                auto found = groups.emplace(id, batches.size());
                if (found.second)
                    batches.push_back(batch(s, at[0], at[3]));
                auto &g = batches[found.first->second];
                auto part = s.part;
                if (parts.size() > 1) {
                    auto used = entry.second;
                    std::sort(used.begin(), used.end());
                    part.used = std::unique(used.begin(), used.end()) - used.begin();
                    indices.push_back(std::move(entry.second));
                    part.ni = indices.back().size();
                    part.index.data = reinterpret_cast<const uint8 *>(indices.back().data());
                    part.index.stride = part.index.component = 4;
                }
                uint32 nv = part.used ? part.used : part.nv;
                check(nv <= 12000000 - g.nv, "world surface geometry budget exceeded");
                g.nv += nv;
                g.ni += part.ni;
                g.parts.push_back(part);
            }
        }
    }
    Batch batch(const Surface &s, int rooms, uint32 probe)
    {
        Batch g;
        g.moving = s.moving;
        g.pane = s.pane;
        g.rooms = rooms;
        g.probe = probe;
        Json pbr = s.source["pbrMetallicRoughness"], ext = s.source["extensions"],
             coat = ext["KHR_materials_clearcoat"], normal = s.source["normalTexture"];
        // The shader reads the last factor as a cut-off, or as see-through when negative.
        g.blended = s.blended;
        double cutoff = s.blended ? -1 : 0, alpha = pbr["baseColorFactor"] ? pbr["baseColorFactor"].item(3).number(1) : 1;
        if (s.source["alphaMode"].str() == "MASK")
            cutoff = std::max(.004, s.source["alphaCutoff"].number(.5));
        Vec albedo = pbr["baseColorFactor"].vec({ 1, 1, 1 }),
            glow = s.source["emissiveFactor"].vec() *
            ext["KHR_materials_emissive_strength"]["emissiveStrength"].number(1);
        g.maps[0] = image(pbr["baseColorTexture"]);
        g.maps[1] = image(normal, WORLD_IMAGE_NORMAL);
        g.maps[2] = image(pbr["metallicRoughnessTexture"]);
        g.maps[3] = s.light;
        double params[] = { pbr["metallicFactor"].number(1), pbr["roughnessFactor"].number(1),
            coat["clearcoatFactor"].number(), coat["clearcoatRoughnessFactor"].number(),
            normal ? normal["scale"].number(1) : 0, 100 * s.source["extras"]["obm_height"].number(), s.baked ? 1. : 0.,
            0, albedo[0], albedo[1], albedo[2], std::max(0., std::min(1., alpha)), glow[0], glow[1], glow[2], cutoff };
        std::copy(params, params + 16, g.props);
        return g;
    }
    void primitive(Json p, const string &name, Json extra, const Matrix &m)
    {
        check(p["mode"].number(4) == 4, "expected triangle mesh");
        Json a = p["attributes"];
        auto xyz = access(a["POSITION"], "VEC3");
        check(xyz.data, "missing position stream");
        auto uv = access(a["TEXCOORD_0"], "VEC2", xyz.count), color = access(a["COLOR_0"], "COLOR", xyz.count),
             idx = access(p["indices"], "SCALAR");
        uint32 count = idx.data ? idx.count : xyz.count;
        check(count % 3 == 0 && (total += count) <= budget, "world geometry budget exceeded or incomplete triangle");
        tally("triangles", total / 3, budget / 3);
        int key = 0;
        Json source;
        if (p["material"]) {
            uint32 index = p["material"].index();
            source = doc["materials"].item(index);
            key = index + 1;
        }
        bool nav = starts(name, "nav_"), shown = !starts(name, "col_"), hidden = !shown,
             solid = extra["collide"].boolean(true) && !starts(name, "nocol_");
        string moving = moverId(extra["obm_mover"]), pane;
        travel = moving.empty() ? 0 : extra["obm_travel"].number() * 100;
        if (extra["breakable"].boolean() && moving.empty() && !nav)
            pane = starts(name, "geo_") || !shown ? name.substr(4) : name;
        if (detailed && extra["obm_surface"].boolean() && !nav && !hidden && !source["extras"]["obm_texture_source"]) {
            queue(p, source, key, moving, pane, m, extra, xyz, idx, uv, color);
            if (!solid)
                return;
            hidden = true;
        }
        check((legacy += count) <= 1800000, "collision and standard surfaces have more than 600,000 triangles");
        tally("collision and standard triangles", legacy / 3, 600000);
        auto mat = nav ? nullptr : material(hidden ? MATERIAL_COLLISION - int(surfaceType(source, shown)) : key, source);
        bool baked = color.data && extra["obm_baked_light"].boolean();
        if (!pane.empty())
            shape(scene.panes[pane], source, shown ? material(key, source) : nullptr, m, xyz, idx, uv);
        auto vertex = [&](uint32 i) {
            uint32 j = idx.index(i);
            Vertex v;
            v.pos = m.point(xyz.xyz(j));
            extend(moving, v.pos);
            if (uv.data) {
                v.u = uv.get(j, 0);
                v.v = uv.get(j, 1);
            }
            if (color.data) {
                v.color = color.rgb(j);
                v.baked = baked;
            }
            return v;
        };
        // People see through what is drawn with holes or see-through.
        bool sight = extra["sight"].boolean(!shown || cover(source, "", false) == COVER_WALL);
        int kind = hidden ? 0 : cover(source, moving, solid),
            flags = (solid ? MESH_SOLID : 0) | (hidden ? MESH_HIDDEN : 0) | (sight ? 0 : MESH_CLEAR) |
            (extra["shots"].boolean(true) ? 0 : MESH_OPEN) | (solid && extra["railing"].boolean() ? MESH_RAIL : 0);
        for (uint32 i = 0; i < count; i += 3) {
            if (i % 12288 == 0 && i)
                report(host, currentProgress);
            Triangle tri = { vertex(i), vertex(i + 2), vertex(i + 1) };
            array<Vec, 3> points = { tri[0].pos, tri[1].pos, tri[2].pos };
            if (nav) {
                check(scene.walk.size() < 10000, "more than 10,000 navigation triangles. Use larger nav triangles");
                scene.walk.push_back(points);
                tally("navigation triangles", scene.walk.size(), 10000);
                continue;
            }
            if (kind)
                scene.rooms.cover(points, kind);
            scene
                .batch(mat, flags, !pane.empty() ? scene.panes[pane].rooms : moving.empty() ? scene.rooms.of(points)
                                                                                            : 0,
                    (points[0] + points[1] + points[2]) * (1 / 3.), moving, mat->draw & 0x200 ? total : 0, pane)
                .add(tri);
        }
    }
    // A pane is one object, whatever it is made of and whichever side faces a room.
    void shape(Pane &pane, Json source, Material *mat, const Matrix &m, const Accessor &xyz, const Accessor &idx, const Accessor &uv)
    {
        if (mat && (!pane.mat || source["alphaMode"].str() == "BLEND"))
            pane.mat = mat;
        RoomSet rooms;
        if (pane.rooms >= 0)
            rooms = scene.rooms.sets[pane.rooms];
        uint32 count = idx.data ? idx.count : xyz.count;
        for (uint32 i = 0; i < count; i += 3) {
            Triangle t;
            for (int k = 0; k < 3; k++) {
                uint32 j = idx.index(i + (3 - k) % 3);
                t[k].pos = m.point(xyz.xyz(j));
                if (uv.data) {
                    t[k].u = uv.get(j, 0);
                    t[k].v = uv.get(j, 1);
                }
            }
            for (int room : RoomSet(scene.rooms.sets[scene.rooms.of({ t[0].pos, t[1].pos, t[2].pos })]))
                if (std::find(rooms.begin(), rooms.end(), room) == rooms.end())
                    rooms.push_back(room);
            if (mat)
                pane.triangles.push_back(t);
        }
        pane.rooms = scene.rooms.set(rooms);
    }
    int currentProgress = 5;
    // Rooms decide where everything else goes, so read their volumes first.
    void survey(uint32 index, const Matrix &parent, int depth)
    {
        check(depth < 64 && surveyed.insert(index).second, "invalid node hierarchy");
        Json n = doc["nodes"].item(index), extra = n["extras"];
        string name = n["name"].str();
        Subject subject("node", name.c_str());
        Matrix m = parent.child(n);
        bool room = starts(name, "room_");
        if (n["mesh"] && (room || starts(name, "portal_"))) {
            Json parts = doc["meshes"].item(n["mesh"].index())["primitives"];
            Box box;
            for (size_t i = 0; i < parts.size(); i++) {
                auto xyz = access(parts.item(i)["attributes"]["POSITION"], "VEC3");
                check(xyz.data && (total += xyz.count) <= budget, "room mesh budget exceeded");
                for (uint32 j = 0; j < xyz.count; j++)
                    box.add(m.point(xyz.xyz(j)));
            }
            if (!room && parts.size())
                scene.rooms.portals.push_back(box);
            else if (room) {
                // Several volumes can make up one room.
                name = extra["room"].str(name.substr(5));
                double bounds[] = { box.lo[0], box.lo[1], box.lo[2], box.hi[0], box.hi[1], box.hi[2] };
                check(parts.size() && host.zone(name.c_str(), bounds), "invalid room name or too many rooms");
                tally("room volumes", ++volumes, 256);
                if (doc["extras"]["obm_rooms"].boolean(true) && !extra["zone"].boolean())
                    scene.rooms.add(name, box);
            }
        }
        Json children = n["children"];
        if (starts(name, "map_") && !n["mesh"] && !children.size()) {
            // A page of the pause map. Blender numbers a name it already has.
            size_t dot = name.size() > 8 ? name.size() - 4 : 0;
            if (dot && name[dot] == '.' && name.find_first_not_of("0123456789", dot + 1) == string::npos)
                name.resize(dot);
            check(name.size() > 4 && name.size() < 64, "a map floor needs a name of at most 59 characters");
            scene.storeys.push_back({ name.substr(4), m.pos[1], {}, nullptr });
        }
        for (size_t i = 0; i < children.size(); i++)
            survey(children.item(i).index(), m, depth + 1);
    }
    void visit(uint32 index, const Matrix &parent, int depth)
    {
        check(depth < 64 && seen.insert(index).second, "invalid node hierarchy");
        Json n = doc["nodes"].item(index), extra = n["extras"];
        string name = n["name"].str("mesh" + decimal(index));
        Subject subject("node", name.c_str());
        Matrix m = parent.child(n);
        Json punctual = n["extensions"]["KHR_lights_punctual"];
        if (name == "start" || starts(name, "object_") || starts(name, "actor_")) {
            check(name.size() <= 60 &&
                    name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.- ") ==
                        string::npos &&
                    !scene.objects.count(name),
                "a marker needs a unique name of up to 60 letters, digits, spaces, dots or dashes");
            auto &o = scene.objects[name];
            o.pos = m.pos;
            o.extra = extra;
            Vec front = m.point({ 0, 0, -1 });
            o.yaw = extra["yaw"].number(atan2(front[0] - m.pos[0], front[2] - m.pos[2]) / rad(1));
            scene.limits.add(m.pos);
        } else if (punctual) {
            Json light = doc["extensions"]["KHR_lights_punctual"]["lights"].item(punctual["light"].index());
            double intensity = light["intensity"].number(1);
            if (light["type"].str() == "point") {
                check(scene.lamps.size() < 4096, "more than 4,096 point lights");
                scene.lamps.push_back({ m.pos, light["color"].vec({ 1, 1, 1 }), intensity, scene.rooms.at(m.pos),
                    scene.rooms.beside(m.pos) });
                tally("point lights", scene.lamps.size(), 4096);
            } else if (light["type"].str() == "directional" && intensity > sun) {
                double len = length(m.z);
                if (m.z[1] > .1 * len) {
                    scene.shadowAxis = m.z * (-1 / len);
                    sun = intensity;
                }
            }
        } else if (n["mesh"] && !starts(name, "portal_") && !starts(name, "room_")) {
            Json parts = doc["meshes"].item(n["mesh"].index())["primitives"];
            for (size_t i = 0; i < parts.size(); i++)
                primitive(parts.item(i), name, extra, m);
        }
        Json children = n["children"];
        for (size_t i = 0; i < children.size(); i++)
            visit(children.item(i).index(), m, depth + 1);
    }
    Marker *door(const string &moving)
    {
        auto it = scene.objects.find("object_Door_" + moving);
        if (moving.empty() || it == scene.objects.end() || !it->second.extra["door"]["hinge"])
            return nullptr;
        string hinge = it->second.extra["door"]["hinge"].str();
        check(hinge == "LEFT" || hinge == "RIGHT" || hinge == "DOUBLE", "invalid hinge");
        return &it->second;
    }
    void emit(Batch &batch, Mesh mesh, const double *plane)
    {
        mesh.surface = WorldSurfaceBegin(batch.nv, batch.ni, batch.maps, batch.probe, batch.props);
        if (!mesh.surface)
            throw string(SDL_GetError());
        for (auto p : batch.parts) {
            for (int i = 0; i < 3; i++)
                p.transform[9 + i] -= mesh.pivot[i];
            if (!WorldSurfaceAppend(p, plane))
                throw string(SDL_GetError());
        }
        float b[6];
        if (!WorldSurfaceFinish(b))
            return;
        Vec lo = { b[0], b[1], b[2] }, hi = { b[3], b[4], b[5] };
        scene.limits.add(lo + mesh.pivot);
        scene.limits.add(hi + mesh.pivot);
        // A bounds proxy keeps native visibility and door controllers intact.
        mesh.add({ Vertex{ lo }, Vertex{ hi }, Vertex{ Vec{ lo[0], hi[1], hi[2] } } });
        scene.meshes.push_back(std::move(mesh));
    }
    void finish()
    {
        // Door markers can follow their geometry. Split leaves and rebase to
        // the correct jamb only once every marker is available.
        group();
        vector<Mesh> old;
        old.swap(scene.meshes);
        scene.batches.clear();
        for (auto &mesh : old) {
            auto d = door(mesh.moving);
            if (!d) {
                scene.meshes.push_back(std::move(mesh));
                continue;
            }
            Json spec = d->extra["door"];
            string hinge = spec["hinge"].str();
            Vec axis = d->axis();
            map<int, size_t> parts;
            for (auto &t : mesh.triangles) {
                int side = hinge == "RIGHT" ? 1 : -1;
                if (hinge == "DOUBLE") {
                    double sum = 0;
                    for (auto &v : t)
                        sum += dot(v.pos - d->pos, axis);
                    side = sum > 0 ? 1 : -1;
                }
                if (!parts.count(side)) {
                    parts[side] = scene.meshes.size();
                    scene.meshes.emplace_back();
                    auto &part = scene.meshes.back();
                    part.hinged = true;
                    part.pivot = d->pos + axis * (side * spec["width"].number() / 2);
                    part.moving = mesh.moving;
                    part.mat = mesh.mat;
                    part.solid = mesh.solid;
                    part.blocks = mesh.blocks;
                    part.hidden = mesh.hidden;
                }
                auto &part = scene.meshes[parts.at(side)];
                for (auto &v : t)
                    v.pos = v.pos - part.pivot;
                part.add(t);
            }
        }
        for (auto &batch : batches) {
            report(host, currentProgress);
            Mesh mesh;
            mesh.mat = material(batch.blended ? MATERIAL_SURFACE_BLENDED : MATERIAL_SURFACE, {});
            mesh.rooms = batch.rooms;
            mesh.moving = batch.moving;
            mesh.pane = batch.pane;
            auto d = door(batch.moving);
            if (!d) {
                emit(batch, mesh, nullptr);
                continue;
            }
            Json spec = d->extra["door"];
            string hinge = spec["hinge"].str();
            Vec axis = d->axis();
            for (int side : { -1, 1 })
                if (hinge == "DOUBLE" || side == (hinge == "RIGHT" ? 1 : -1)) {
                    double off = side * spec["width"].number() / 2, plane[] = { axis[0], 0, axis[2], -off };
                    mesh.hinged = true;
                    mesh.pivot = d->pos + axis * off;
                    emit(batch, mesh, hinge == "DOUBLE" ? plane : nullptr);
                }
        }
        check(scene.objects.count("start") && !scene.meshes.empty(), "world needs geometry and a start marker");
    }
};
} // namespace
Mesh &Scene::batch(Material *mat, int flags, int rooms, const Vec &at, const string &moving, int owner, const string &pane)
{
    BatchKey key = { { int64(reinterpret_cast<uintptr>(mat)), flags, rooms, owner }, moving, pane };
    // Collision that nobody sees has nothing to cull, so its blocks are larger.
    if (moving.empty() && pane.empty())
        for (int i = 0; i < 3; i++)
            std::get<0>(key)[4 + i] = int64(floor(flags & MESH_HIDDEN ? at[i] / 6400 + .5 : at[i] / 1600));
    // A collision window names its chunk of 16 triangles with seven bits.
    size_t capacity = flags & MESH_SOLID ? 128 * 16 : 255 * 16;
    auto entry = batches.emplace(key, meshes.size());
    if (!entry.second && meshes[entry.first->second].triangles.size() < capacity)
        return meshes[entry.first->second];
    entry.first->second = meshes.size();
    meshes.emplace_back();
    auto &mesh = meshes.back();
    mesh.mat = mat;
    mesh.solid = flags & MESH_SOLID;
    mesh.hidden = flags & MESH_HIDDEN;
    mesh.railing = flags & MESH_RAIL;
    // The engine tests COLIMASK_NoWalk (16) for sight and COLIMASK_Sight (32)
    // for people's feet. Shots, thrown things and marks use Background (2).
    if (mesh.solid)
        mesh.blocks = 0x60 | (flags & MESH_CLEAR ? 0 : 16) | (flags & MESH_OPEN ? 0 : 2);
    mesh.rooms = rooms;
    mesh.moving = moving;
    mesh.pane = pane;
    return mesh;
}
void loadModel(const Host &host, Scene &scene, Json doc, const uint8 *binary, size_t size)
{
    report(host, 5);
    Reader reader(host, scene, doc, binary, size);
    scene.refs = doc["extras"]["obm_assets"];
    Json roots = doc["scenes"].item(doc["scene"] ? doc["scene"].index() : 0)["nodes"];
    for (size_t i = 0; i < roots.size(); i++)
        reader.survey(roots.item(i).index(), Matrix{}, 0);
    scene.rooms.arrange();
    reader.reflections();
    for (size_t i = 0; i < roots.size(); i++) {
        reader.visit(roots.item(i).index(), Matrix{}, 0);
        reader.currentProgress = 10 + 20 * (i + 1) / roots.size();
        report(host, reader.currentProgress);
    }
    reader.finish();
    if (!WorldSurfaceImagesPrepare(host.progress, reader.currentProgress, 55))
        throw string(SDL_GetError());
}
} // namespace World
