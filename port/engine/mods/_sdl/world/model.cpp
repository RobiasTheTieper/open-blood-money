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
struct Batch {
    uint32 nv = 0, ni = 0, maps[4] = {};
    double props[16] = {};
    string moving;
    vector<WorldPrimitive> parts;
};
struct Reader {
    const Host &host;
    Scene &scene;
    Json doc;
    const uint8 *binary;
    size_t size;
    bool detailed;
    uint32 budget, total = 0, legacy = 0;
    double sun = 0;
    set<uint32> seen;
    map<Material *, size_t> decoration;
    IdMap images;
    map<string, size_t> groups;
    vector<Batch> batches;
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
    uint32 image(Json ref, bool atlas = false)
    {
        if (!ref)
            return 0;
        check(atlas || ref["texCoord"].number() == 0, "world surfaces require UV0");
        uint32 key = imageView(ref);
        auto &id = images[key];
        if (!id) {
            auto data = view(key);
            id = WorldSurfaceImage(data.data, data.length);
            if (!id)
                throw string(SDL_GetError());
        }
        return id;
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
    Material *material(int key, Json source)
    {
        auto entry = scene.materials.emplace(key, Material{});
        auto &mat = entry.first->second;
        if (!entry.second || key == -1)
            return &mat;
        Json pbr = source["pbrMetallicRoughness"], base = pbr["baseColorTexture"], extra = source["extras"];
        mat.color = pbr["baseColorFactor"].vec({ 1, 1, 1 });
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
    void queue(Json p, Json source, int key, const string &moving, const Matrix &m, Json extra, Accessor xyz,
        Accessor idx, Accessor uv, Accessor color)
    {
        Json atlas = extra["obm_lightmap"];
        bool baked = extra["obm_baked_light"].boolean();
        auto light = image(atlas, true);
        string id = std::to_string(key) + ":" + moving + (baked ? ":lit" : ":plain") + ":" + std::to_string(light);
        auto entry = groups.emplace(id, batches.size());
        if (entry.second) {
            batches.emplace_back();
            auto &g = batches.back();
            g.moving = moving;
            Json pbr = source["pbrMetallicRoughness"], ext = source["extensions"],
                 coat = ext["KHR_materials_clearcoat"], normal = source["normalTexture"];
            Vec albedo = pbr["baseColorFactor"].vec({ 1, 1, 1 }),
                glow = source["emissiveFactor"].vec() *
                ext["KHR_materials_emissive_strength"]["emissiveStrength"].number(1);
            g.maps[0] = image(pbr["baseColorTexture"]);
            g.maps[1] = image(normal);
            g.maps[2] = image(pbr["metallicRoughnessTexture"]);
            g.maps[3] = light;
            double params[] = { pbr["metallicFactor"].number(1), pbr["roughnessFactor"].number(1),
                coat["clearcoatFactor"].number(), coat["clearcoatRoughnessFactor"].number(),
                normal ? normal["scale"].number(1) : 0, 100 * source["extras"]["obm_height"].number(), baked ? 1. : 0.,
                0, albedo[0], albedo[1], albedo[2], 1, glow[0], glow[1], glow[2], 0 };
            std::copy(params, params + 16, g.props);
        }
        Batch &g = batches[entry.first->second];
        WorldPrimitive part = {};
        part.nv = xyz.count;
        part.ni = idx.data ? idx.count : xyz.count;
        check(part.nv <= 12000000 - g.nv, "world surface geometry budget exceeded");
        part.pos = xyz;
        part.index = idx;
        part.uv = uv;
        part.color = color;
        part.normal = access(p["attributes"]["NORMAL"], "VEC3", part.nv);
        if (atlas)
            part.lightUV = access(
                p["attributes"][("TEXCOORD_" + std::to_string(atlas["texCoord"].index())).c_str()], "VEC2", part.nv);
        int i = 0;
        for (auto v : { m.x, m.y, m.z, m.pos })
            for (double a : v)
                part.transform[i++] = a;
        g.nv += part.nv;
        g.ni += part.ni;
        g.parts.push_back(part);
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
        int key = 0;
        Json source;
        if (p["material"]) {
            uint32 index = p["material"].index();
            source = doc["materials"].item(index);
            key = index + 1;
        }
        bool nav = starts(name, "nav_"), hidden = starts(name, "col_"),
             solid = extra["collide"].boolean(true) && !starts(name, "nocol_");
        string moving = moverId(extra["obm_mover"]);
        if (detailed && extra["obm_surface"].boolean() && !nav && !hidden && !source["extras"]["obm_texture_source"]) {
            queue(p, source, key, moving, m, extra, xyz, idx, uv, color);
            if (!solid)
                return;
            hidden = true;
        }
        check((legacy += count) <= 1800000, "world collision and legacy geometry budget exceeded");
        auto mat = material(detailed && hidden ? -1 : key, source);
        bool baked = color.data && extra["obm_baked_light"].boolean();
        auto vertex = [&](uint32 i) {
            uint32 j = idx.index(i);
            Vertex v;
            v.pos = m.point(xyz.xyz(j));
            scene.limits.add(v.pos);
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
        auto &meshes = scene.meshes;
        bool batch = !solid && !hidden && moving.empty();
        for (uint32 i = 0; i < count; i += 3) {
            if (i % 12288 == 0 && i)
                report(host, currentProgress);
            Triangle tri = { vertex(i), vertex(i + 2), vertex(i + 1) };
            if (nav) {
                check(scene.walk.size() < 10000, "navigation mesh too large");
                scene.walk.push_back({ tri[0].pos, tri[1].pos, tri[2].pos });
                continue;
            }
            Mesh *mesh = meshes.empty() ? nullptr : &meshes.back();
            if (batch)
                mesh = decoration.count(mat) ? &meshes[decoration.at(mat)] : nullptr;
            size_t capacity = solid ? 192 : batch ? 255 * 16
                                                  : 768;
            if (!mesh || mesh->moving != moving || mesh->mat != mat || mesh->solid != solid || mesh->hidden != hidden ||
                mesh->triangles.size() >= capacity) {
                check(meshes.size() < 2047, "too many world mesh batches");
                meshes.emplace_back();
                mesh = &meshes.back();
                mesh->mat = mat;
                mesh->solid = solid;
                mesh->hidden = hidden;
                mesh->moving = moving;
                if (batch)
                    decoration[mat] = meshes.size() - 1;
            }
            mesh->add(tri);
        }
    }
    int currentProgress = 5;
    void visit(uint32 index, const Matrix &parent, int depth)
    {
        check(depth < 64 && seen.insert(index).second, "invalid node hierarchy");
        Json n = doc["nodes"].item(index), extra = n["extras"];
        Matrix m = parent.child(n);
        string name = n["name"].str("mesh" + std::to_string(index));
        Json punctual = n["extensions"]["KHR_lights_punctual"];
        if (name == "start" || starts(name, "object_") || starts(name, "actor_")) {
            check(name.size() <= 60 &&
                    name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.- ") ==
                        string::npos &&
                    !scene.objects.count(name),
                "invalid or duplicate marker");
            auto &o = scene.objects[name];
            o.pos = m.pos;
            o.extra = extra;
            Vec front = m.point({ 0, 0, -1 });
            o.yaw = extra["yaw"].number(atan2(front[0] - m.pos[0], front[2] - m.pos[2]) / rad(1));
            scene.limits.add(m.pos);
        } else if (punctual) {
            Json light = doc["extensions"]["KHR_lights_punctual"]["lights"].item(punctual["light"].index());
            double intensity = light["intensity"].number(1);
            if (light["type"].str() == "point" && scene.lamps.size() < 64)
                scene.lamps.push_back({ m.pos, light["color"].vec({ 1, 1, 1 }), intensity });
            else if (light["type"].str() == "directional" && intensity > sun) {
                double len = length(m.z);
                if (m.z[1] > .1 * len) {
                    scene.shadowAxis = m.z * (-1 / len);
                    sun = intensity;
                }
            }
        } else if (n["mesh"] && !starts(name, "portal_")) {
            Json parts = doc["meshes"].item(n["mesh"].index())["primitives"];
            if (starts(name, "room_")) {
                Box box;
                for (size_t i = 0; i < parts.size(); i++) {
                    auto xyz = access(parts.item(i)["attributes"]["POSITION"], "VEC3");
                    check(xyz.data && (total += xyz.count) <= budget, "room mesh budget exceeded");
                    for (uint32 j = 0; j < xyz.count; j++)
                        box.add(m.point(xyz.xyz(j)));
                }
                double bounds[] = { box.lo[0], box.lo[1], box.lo[2], box.hi[0], box.hi[1], box.hi[2] };
                check(parts.size() && host.zone(name.c_str() + 5, bounds), "invalid room name or too many rooms");
            } else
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
        mesh.surface = WorldSurfaceBegin(batch.nv, batch.ni, batch.maps, batch.props);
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
        vector<Mesh> old;
        old.swap(scene.meshes);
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
                    part.hidden = mesh.hidden;
                }
                auto &part = scene.meshes[parts.at(side)];
                for (auto &v : t)
                    v.pos = v.pos - part.pivot;
                part.add(t);
            }
        }
        for (auto &batch : batches) {
            report(host, 50);
            Mesh mesh;
            mesh.mat = &scene.materials[-1];
            mesh.moving = batch.moving;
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
        check(scene.objects.count("start") && !scene.meshes.empty() && scene.meshes.size() < 2048,
            "world needs geometry and a start marker");
    }
};
} // namespace
void loadModel(const Host &host, Scene &scene, Json doc, const uint8 *binary, size_t size)
{
    report(host, 5);
    Reader reader(host, scene, doc, binary, size);
    scene.refs = doc["extras"]["obm_assets"];
    Json roots = doc["scenes"].item(doc["scene"] ? doc["scene"].index() : 0)["nodes"];
    for (size_t i = 0; i < roots.size(); i++) {
        reader.visit(roots.item(i).index(), Matrix{}, 0);
        reader.currentProgress = 10 + 40 * (i + 1) / roots.size();
        report(host, reader.currentProgress);
    }
    reader.finish();
}
} // namespace World
