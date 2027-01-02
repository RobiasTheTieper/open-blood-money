#include "reader.h"
#include "engine/system/_sdl/pcdata/pcmaterialfx.h"
#include <functional>
#include "engine/mods/_sdl/modglbparse.h"

namespace World {
void appearance(Node *n, Appearance ref)
{
    put(n->record, 12, ref.handle);
    put(n->props, 81, ref.handle);
    put(n->props, 88, ref.variant);
}
Textures::Textures(const Host &host, const string &mission) : tex(resource(host, "TEX", mission), true)
{
    Bytes list = tex.get(at(tex.data, 0));
    for (size_t i = 0; i < at(list, 0); i++) {
        auto id = at(list, 4 + i * 4);
        handles += word(id);
        used.insert(half(tex.get(id), 64));
    }
}
uint32 Textures::reserve()
{
    while (used.count(next))
        ++next;
    check(next < 2048, "more than 2,047 textures");
    tally("texture numbers", next, 2047);
    return next++;
}
void Textures::add(Material &mat)
{
    Subject subject("material", mat.name.c_str());
    mat.id = reserve();
    uint32 w = 8, h = 8;
    Bytes pixels;
    if (mat.png) {
        check(ModGlbPngSizeAllowed(mat.png, mat.pngSize, &w, &h), "expected embedded PNG texture");
        SDL_Surface *src = SDL_LoadPNG_IO(SDL_IOFromConstMem(mat.png, mat.pngSize), true);
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> rgba(
            src ? SDL_ConvertSurface(src, SDL_PIXELFORMAT_RGBA32) : nullptr, SDL_DestroySurface);
        SDL_DestroySurface(src);
        check(rgba && rgba->w == int(w) && rgba->h == int(h), "cannot decode PNG");
        pixels.reserve(size_t(w) * h * 4);
        for (uint32 y = 0; y < h; y++)
            pixels.append(static_cast<char *>(rgba->pixels) + size_t(y) * rgba->pitch, w * 4);
    } else
        pixels = Bytes(256, char(255));
    total += pixels.size();
    tally("MiB of standard textures", (total + (1 << 20) - 1) >> 20, 192);
    check(total <= 192 * 1024 * 1024, "textures take more than 192 MiB uncompressed. Use smaller images or high-detail surfaces");
    define(mat.id, w, h, pixels, std::max(1u, mat.surface));
}
void Textures::define(uint32 id, uint32 w, uint32 h, const Bytes &pixels, uint32 surface)
{
    Bytes pctx = "PCTX" + word(3) + u16(w) + u16(h) + word(1) + zeros(16) + word(128) + word(pixels.size()) + zeros(88) + pixels;
    uint32 handle = tex.add(pctx);
    Bytes name = "world" + decimal(id);
    name.resize(24);
    handles += word(tex.add(u16(w) + u16(h) + zeros(16) + name + word(handle) + word(0) + word(0x50430003) +
        word(pctx.size()) + f32(1) + u16(id) + u16(0) + word(0x3f700000) + word(0) + word(handle) +
        word(surface) + word(1) + zeros(8)));
}
uint32 Textures::image(uint32 w, uint32 h, const Bytes &pixels, uint32 surface)
{
    uint32 id = reserve();
    define(id, w, h, pixels, surface);
    return id;
}
Bytes Textures::record(uint32 id)
{
    for (size_t i = 0; i < handles.size(); i += 4) {
        Bytes rec = tex.get(at(handles, i));
        if (half(rec, 64) == id)
            return rec;
    }
    throw "missing installed texture";
}
void Textures::finish(const Host &host)
{
    auto list = tex.add(word(handles.size() / 4) + handles);
    tex.finish(host, list);
}
namespace {
struct Request {
    Json ref;
    Appearance *actor;
};
struct Group {
    vector<Material *> materials;
    vector<Request> requests;
};
using Edit = std::function<void(Bytes &)>;
struct Importer {
    Builder &builder;
    Textures &dest;
    string code;
    std::unique_ptr<Blocks> tex, prm;
    map<uint32, Bytes> entries;
    map<std::pair<uint32, uint32>, uint32> retyped;
    IdMap ids, mapped = { { 0, 0 } }, skip;
    map<uint32, set<uint32> > arrays;
    int depth = 0, instances = 0;
    Importer(Builder &b, Textures &d, const string &mission) : builder(b), dest(d), code(mission)
    {
        if (code == "M01")
            return;
        tex.reset(new Blocks(resource(b.host, "TEX", code), true));
        Bytes list = tex->get(at(tex->data, 0));
        for (size_t i = 0; i < at(list, 0); i++) {
            Bytes rec = tex->get(at(list, 4 + 4 * i));
            entries[half(rec, 64)] = rec;
        }
    }
    // A surface type other than the texture's own needs a record of its own.
    uint32 surfaced(uint32 id, uint32 surface)
    {
        if (!surface || !id)
            return id;
        auto &value = retyped[{ id, surface }];
        if (!value) {
            Bytes rec = dest.record(id);
            value = dest.reserve();
            put(rec, 64, uint16(value));
            put(rec, 80, surface);
            dest.handles += word(dest.tex.add(rec));
        }
        return value;
    }
    uint32 texture(uint32 id)
    {
        if (!tex)
            return id;
        if (ids.count(id))
            return ids.at(id);
        if (!entries.count(id))
            return 0;
        check(++depth < 512, "cyclic texture dependencies");
        Bytes rec = entries.at(id), pixels = tex->get(at(rec, 44));
        uint32 value = ids[id] = dest.reserve();
        uint32 faces = at(pixels, 28);
        if (starts(pixels, "PCTX") && faces) {
            for (size_t i = 0; i < 6; i++) {
                size_t k = faces + i * 4;
                uint32 target = texture(at(pixels, k));
                put(pixels, k, target);
            }
        }
        // An animated texture lists its frames: their number, then the texture of each.
        if (uint32 list = at(rec, 48)) {
            Bytes frames = tex->get(list);
            for (uint32 i = 1, count = at(frames, 0); i <= count; i++) {
                uint32 target = texture(at(frames, i * 4));
                put(frames, i * 4, target ? target : value);
            }
            put(rec, 48, dest.tex.add(frames));
        }
        uint32 handle = dest.tex.add(pixels);
        put(rec, 44, handle);
        put(rec, 76, handle);
        put(rec, 64, uint16(value));
        dest.handles += word(dest.tex.add(rec));
        --depth;
        return value;
    }
    Bytes effects(const Bytes &r, int kind)
    {
        size_t base = kind == 1 ? 144 : kind == 6 ? 96
                                                  : 72;
        if (r.size() < base + 4 || r.compare(base, 4, "PMFX"))
            return {};
        Bytes fx = slice(r, base, sizeof(SPcMaterialExtension));
        for (int k : { 8, 10, 12, 14, 16, 18, 20, 22, 140, 228, 230, 232, 234, 236 }) {
            auto id = half(fx, k);
            if (id)
                put(fx, k, uint16(texture(id)));
        }
        return fx;
    }
    Blocks &source() { return prm ? *prm : builder.prim; }
    // Reserve handles before following links. A costume can refer back to its rig.
    uint32 relocate(uint32 h, const Edit &edit = {})
    {
        if (!prm)
            return h;
        if (mapped.count(h))
            return mapped.at(h);
        check(++depth < 512, "installed model chain too deep");
        Bytes bytes = prm->get(h);
        uint32 id = mapped[h] = builder.prim.add(bytes);
        if (edit) {
            edit(bytes);
            builder.prim.update(id, bytes);
        }
        --depth;
        return id;
    }
    void link(Bytes &s, size_t k, const Edit &edit = {})
    {
        // The upper three bits are flags (PrimHandleData in primhandlesdl.h).
        uint32 h = at(s, k);
        put(s, k, (h & 0xe0000000u) | relocate(h & 0x1fffffffu, edit));
    }
    void material(Bytes &s, size_t k)
    {
        uint16 id = half(s, k);
        if (id && id != 65535)
            put(s, k, uint16(texture(id)));
    }
    void select(const map<uint32, set<uint32> > &selected)
    {
        if (!prm)
            return;
        for (auto &entry : selected) {
            auto h = entry.first;
            const auto &wanted = entry.second;
            Bytes root = prm->get(h);
            if (half(root, 2) != 1 || !at(root, 120) || wanted.count(0))
                continue;
            uint32 arrayId = at(root, 120);
            Bytes variants = prm->get(arrayId);
            set<uint32> keep = { h };
            for (auto id : wanted) {
                check(id < byte(root, 76) && at(variants, id * 8), "unavailable costume variant");
                Bytes list = prm->get(at(variants, id * 8 + 4));
                for (size_t i = 0; i < at(variants, id * 8); i++)
                    keep.insert(at(list, 32 * i + 28));
            }
            arrays[arrayId] = wanted;
            set<uint32> seen;
            for (uint32 part = at(root, 8); part;) {
                check(seen.insert(part).second, "cyclic model");
                uint32 next = at(prm->get(part), 8);
                if (!keep.count(part))
                    skip[part] = next;
                part = next;
            }
        }
    }
    void setup(Bytes &r)
    {
        auto next = at(r, 8);
        size_t hops = 0;
        while (skip.count(next)) {
            check(++hops <= skip.size(), "cyclic model");
            next = skip.at(next);
        }
        put(r, 8, next);
        material(r, 4);
        link(r, 24, [&](Bytes &b) {
            if (b.size() == 80)
                link(b, 72);
        });
        link(r, 8, [&](Bytes &b) { primitive(b); });
    }
    void variants(Bytes &a, int count, uint32 id)
    {
        for (int i = 0; i < count; i++) {
            if (arrays.count(id) && !arrays.at(id).count(i)) {
                put(a, i * 8, 0u);
                put(a, i * 8 + 4, 0u);
            }
            uint32 n = at(a, i * 8);
            link(a, i * 8 + 4, [&](Bytes &list) {
                for (size_t j = 0; j < n; j++) {
                    Bytes v = slice(list, 32 * j, 32);
                    setup(v);
                    link(v, 28, [&](Bytes &b) { primitive(b); });
                    list.replace(32 * j, 32, v);
                }
            });
        }
    }
    void primitive(Bytes &r)
    {
        int kind = half(r, 2);
        check(kind == 0 || kind == 1 || kind == 6, "unsupported installed model type");
        setup(r);
        for (int k : { 32, 36, 40, 44, 56 })
            link(r, k);
        put(r, 48, 0u);
        link(r, 60, [&](Bytes &chunks) {
            for (int i = 0; i < byte(r, 67); i++)
                link(chunks, i * (kind == 1 ? 36 : 28) + 4);
        });
        if (kind == 1) {
            for (int k = 80; k <= 140; k += 4) {
                if (k == 120)
                    link(r, k, [&](Bytes &a) { variants(a, byte(r, 76), at(r, k)); });
                else if (k == 136)
                    link(r, k, [&](Bytes &p) {
                        link(p, 0);
                        link(p, 4);
                        link(p, 12);
                    });
                else
                    link(r, k);
            }
        } else if (kind == 6) {
            link(r, 72);
            link(r, 76);
            material(r, 92);
            material(r, 94);
        }
        Bytes fx = effects(r, kind);
        if (!fx.empty())
            r.replace(kind == 1 ? 144 : kind == 6 ? 96
                                                  : 72,
                fx.size(), fx);
    }
    uint32 copy(uint32 h)
    {
        return relocate(h, [&](Bytes &r) { primitive(r); });
    }
    Appearance model(Node *n)
    {
        check(n && byte(n->props, 87) == 9, "unsupported appearance");
        auto h = at(n->record, 12);
        check(h && half(source().get(h), 2) == 1, "expected a character rig");
        return { copy(h), at(n->props, 88) };
    }
    static vector<Vec> stream(const Bytes &data, size_t pos, int count)
    {
        Vec p = {};
        for (int i = 0; i < 3; i++)
            p[i] = read<int32>(data, pos + 4 * i);
        bool small = byte(data, pos + 31) == 0x6e;
        pos += 32;
        vector<Vec> result;
        for (int i = 0; i < count; i++) {
            for (int k = 0; k < 3; k++)
                p[k] += small ? int(read<signed char>(data, pos + k)) : int(read<int16>(data, pos + 2 * k));
            result.push_back(p);
            pos += small ? 4 : 8;
        }
        return result;
    }
    void prop(Json ref, uint32 h)
    {
        auto &scene = builder.scene;
        Box box;
        set<uint32> seen;
        vector<Mesh> parts;
        size_t triangles = 0;
        while (h) {
            check(seen.insert(h).second, "cyclic model");
            Bytes r = source().get(h);
            h = at(r, 8);
            int kind = half(r, 2);
            if ((kind != 0 && kind != 6) || (at(r, 16) & 0x800000) || !at(r, 60))
                continue;
            parts.emplace_back();
            auto &part = parts.back();
            part.mat = material(texture(half(r, 4)), at(r, 16) & 0x4e303, byte(r, 66), at(r, 20),
                kind ? Bytes{} : effects(r, kind));
            Bytes xyz = source().get(at(r, 32)), uv = at(r, 56) ? source().get(at(r, 56)) : Bytes{},
                  chunks = source().get(at(r, 60));
            double scaleUV = read<float>(r, 68);
            int strips = half(r, 28);
            size_t a = 0, b = 0;
            for (int i = 0; i < byte(r, 67); i++) {
                size_t off = i * 28;
                int ns = byte(chunks, off + 2), n = byte(chunks, off + 3);
                Bytes sizes = source().get(at(chunks, off + 4));
                double scale = read<float>(chunks, off + 8);
                auto pos = stream(xyz, a, n);
                vector<Vec> coords = uv.empty() ? vector<Vec>(n) : stream(uv, b, n);
                a += byte(chunks, off) * 16;
                b += byte(chunks, off + 1) * 16;
                vector<Vertex> points;
                for (int j = 0; j < n; j++) {
                    points.push_back({ pos[j] * scale, coords[j][0] * scaleUV, coords[j][1] * scaleUV });
                    box.add(points.back().pos);
                }
                int base = 0;
                for (int j = 0; j < ns && (kind || strips > 0); j++, strips--) {
                    int length = byte(sizes, j);
                    check(base + length <= n, "invalid prop strip");
                    for (int k = 0; k < length - 2; k++) {
                        int v = base + k, swap = k % 2;
                        check(++triangles <= 2047 * 192, "prop geometry budget exceeded");
                        part.triangles.push_back({ points[v], points[v + 2 - swap], points[v + 1 + swap] });
                    }
                    base += length;
                }
            }
        }
        check(triangles, "no visible geometry for prop");
        Vec pivot = box.center();
        pivot[1] = box.lo[1];
        Json matrix = ref["matrix"];
        string moving = moverId(ref["mover"]);
        bool solid = ref["solid"].boolean(true);
        Box placed;
        for (auto &part : parts)
            for (auto &tri : part.triangles)
                for (auto &v : tri) {
                    Vec p = v.pos - pivot;
                    auto row = [&](int i) {
                        Json r = matrix.item(i);
                        return dot(r.vec(), { p[0], p[2], p[1] }) + 100 * r.item(3).number();
                    };
                    v.pos = { row(0), row(2), row(1) };
                    placed.add(v.pos);
                }
        scene.limits.add(placed.lo);
        scene.limits.add(placed.hi);
        if (!moving.empty()) {
            scene.movers[moving].add(placed.lo);
            scene.movers[moving].add(placed.hi);
        }
        // Furniture stands in one room or a doorway. A larger piece, such as a
        // stretch of wall, is shared out triangle by triangle.
        int home = moving.empty() ? scene.rooms.around(placed) : 0;
        ++instances;
        for (auto &part : parts) {
            bool blended = part.mat->draw & 0x300;
            int kind = part.mat->draw & 3 ? 0 : blended ? (solid && moving.empty() ? COVER_GLASS : 0)
                : moving.empty()                        ? COVER_WALL
                                                        : COVER_DOOR;
            for (auto &tri : part.triangles) {
                array<Vec, 3> points = { tri[0].pos, tri[1].pos, tri[2].pos };
                if (kind)
                    scene.rooms.cover(points, kind);
                // Blended pieces are sorted one by one.
                scene
                    .batch(part.mat, (solid ? MESH_SOLID : 0) | (kind == COVER_WALL || kind == COVER_DOOR ? 0 : MESH_CLEAR), home < 0 ? scene.rooms.of(points) : home,
                        (points[0] + points[1] + points[2]) * (1 / 3.), moving, blended ? instances : 0)
                    .add(tri);
            }
        }
    }
    // Placements of the same furniture share a material, so they can share a
    // batch as well. The model's own colour (a car's paint, its dark windows)
    // is the texture's tint; the lighting takes the root of a material's.
    Material *material(uint32 id, uint32 draw, uint32 cutoff, uint32 tint, const Bytes &effects)
    {
        auto &scene = builder.scene;
        string key = decimal(id) + ":" + decimal(draw) + ":" + decimal(cutoff) + ":" + decimal(tint) + ":" + effects;
        auto &mat = scene.shared[key];
        if (!mat) {
            scene.props.emplace_back();
            mat = &scene.props.back();
            mat->id = id;
            mat->draw = draw;
            mat->cutoff = cutoff;
            for (int k = 0; k < 3; k++)
                mat->color[k] = pow(((tint >> 8 * k) & 255) / 255., 2);
            mat->effects = effects;
        }
        return mat;
    }
    // The outfit that belongs to a person or a clothing bundle, by its reference to it.
    static Node *worn(const Library &bank, const Node *n)
    {
        Node *found = nullptr;
        eachString(n->props, [&](size_t k) {
            auto it = bank.paths.find(lower(bank.strings.at(at(n->props, k))));
            if (!found && it != bank.paths.end() && it->second->type == 0x100446)
                found = it->second;
        });
        return found;
    }
    // Copies an outfit with what the game knows of it: its name in the prompt, its quality, the
    // weapons that go with it and its disguise group.
    Node *outfit(const Library &bank, Node *n, int number)
    {
        auto &lib = builder.lib;
        auto src = lib.find("root\\m01/m01_characters.zip\\clothbundles!hmas_chileanguard_01");
        auto copy = lib.clone(src, n->name);
        // The shared part ends with the clothing bundle's group and the sound of the shoes, which
        // are this scene's. The rest names things of another scene.
        size_t shared = 0, last = 0;
        eachString(src->props, [&](size_t k) {
            if (!shared && starts(lower(lib.strings.at(at(src->props, k))), "root\\"))
                shared = k + 9;
        });
        Bytes props = n->props;
        check(shared && shared < props.size(), "unsupported outfit");
        const string shelf = "alllevels/equipment.zip\\";
        eachString(n->props, [&](size_t k) {
            string value = bank.strings.at(at(n->props, k)), path = lower(value);
            size_t item = path.find(shelf);
            if (item != string::npos) {
                auto it = lib.paths.find("root\\m01/m01_characters.zip\\" + path.substr(item));
                value = it == lib.paths.end() ? "" : it->second->path;
            } else if (starts(path, "root\\"))
                value = "";
            put(props, k, at(lib.token(value), 1));
            last = k;
        });
        // Missions count their groups from 1. The number stands before a flag and the name.
        size_t group = last - 7;
        check(group > shared && byte(props, group - 1) == 9, "unsupported outfit");
        if (int32(at(props, group)) > 0)
            put(props, group, uint32(at(props, group) + number * 100));
        props.replace(0, shared, slice(src->props, 0, shared));
        copy->props = props;
        return copy;
    }
    void import(const vector<Request> &refs)
    {
        auto &lib = builder.lib;
        auto &imported = builder.scene.imported;
        std::unique_ptr<Library> other;
        if (code != "M01") {
            other.reset(new Library(builder.host, code));
            prm.reset(new Blocks(resource(builder.host, "PRM", code), false));
        }
        auto &bank = other ? *other : lib;
        map<uint32, set<uint32> > selected;
        map<string, Node *> clothes;
        auto selectNode = [&](Node *n) {
            auto h = at(n->record, 12);
            if (h && n->props.size() > 87 && byte(n->props, 87) == 9)
                selected[h].insert(at(n->props, 88));
        };
        map<string, Node *> found;
        auto lookup = [&](Json ref) {
            string kind = ref["kind"].str(), name = ref["name"].str();
            uint32 number = ref["geom"].index();
            auto entry = found.emplace(kind + ":" + name + ":" + decimal(number), nullptr);
            if (!entry.second)
                return entry.first->second;
            string within = "\\" + name + "\\";
            auto matches = [&](Node *n) {
                if (kind == "actor")
                    return n->type == 0x2003e9 && n->path.find(within) != string::npos;
                return n->name == name && n->type == (kind == "prop" ? 0x200002u : kind == "outfit" ? 0x100446u
                                                                                                    : 0x100428u);
            };
            // Releases of the game number their objects differently and share
            // the names. Several objects can have one name: take the nearest.
            Node *best = nullptr;
            uint32 distance = 0;
            auto it = bank.numbers.find(number);
            if (it != bank.numbers.end() && matches(it->second))
                best = it->second;
            else
                for (auto &other : bank.numbers) {
                    uint32 d = other.first > number ? other.first - number : number - other.first;
                    if ((!best || d < distance) && matches(other.second)) {
                        best = other.second;
                        distance = d;
                    }
                }
            if (!best)
                SDL_Log("world: this copy of the game has no %s %s in %s", kind.c_str(), name.c_str(), code.c_str());
            return entry.first->second = best;
        };
        for (auto &r : refs) {
            Node *n = lookup(r.ref);
            if (!n)
                continue;
            Node *suit = n->type == 0x100446 ? n : nullptr;
            if (n->type == 0x2003e9) {
                selectNode(n);
                suit = other ? worn(bank, n) : nullptr;
            }
            if (suit && other)
                clothes[suit->name] = suit;
            if (suit)
                for (auto child : suit->children)
                    if (child->name == "Ground")
                        selectNode(child);
        }
        select(selected);
        for (auto &r : refs) {
            Json ref = r.ref;
            Node *n = lookup(ref);
            string kind = ref["kind"].str(), name = ref["name"].str();
            Subject subject(kind.c_str(), name.c_str());
            // A level still plays without a chair or in another costume. Its
            // script counts on the pickups and disguises.
            check(n || r.actor || kind == "prop", "this copy of the game has no such object");
            if (!n)
                continue;
            if (r.actor) {
                *r.actor = model(n);
                if (Node *suit = worn(bank, n))
                    r.actor->outfit = suit->name;
                continue;
            }
            if (kind == "prop") {
                prop(ref, at(n->record, 12));
                continue;
            }
            if (imported.count(name))
                continue;
            if (kind == "outfit")
                continue; // below, with the clothes of the people
            {
                auto &p = n->props;
                check(byte(p, 94) == 14 && byte(p, 99) == 14, "unsupported pickup");
                Bytes props = lib.common() + slice(p, 85, 9);
                props += lib.token(bank.strings.at(at(p, 95)), 14);
                props += lib.token(bank.strings.at(at(p, 100)), 14);
                Bytes empty = lib.token("");
                props += flag(false) + i32(0) + flag(true) + empty + empty + empty + tag(7) + tag(1) + flag(true) +
                    flag(true) + endObject();
                auto item = lib.node(name, n->type, n->flags, props);
                for (auto c : n->children)
                    if (c->type == 0x200006 || c->type == 0x200002) {
                        auto h = copy(at(c->record, 12));
                        Bytes value =
                            tag(2) + lib.token("BOUNDING_Static", 14) + slice(c->props, 6, 74) + i32(h) + flag(false);
                        if (c->type == 0x200006)
                            value += i32(at(c->props, 88)) + i32(0) + empty;
                        item->insert(lib.node(c->name, c->type, c->flags, value + endObject(), h));
                    }
                imported[name] = item;
            }
        }
        for (auto &entry : clothes) {
            if (imported.count(entry.first))
                continue;
            Subject subject("outfit", entry.first.c_str());
            Node *modelNode = nullptr;
            for (auto c : entry.second->children)
                if (c->name == "Ground")
                    modelNode = c;
            check(modelNode, "unsupported outfit");
            auto copy = outfit(bank, entry.second, SDL_atoi(code.c_str() + 1));
            auto src = lib.find("root\\m01/m01_characters.zip\\clothbundles!hmas_chileanguard_01");
            appearance(copy->insert(lib.clone(src->first(), "Ground")), model(modelNode));
            imported[entry.first] = copy;
        }
    }
};
} // namespace
void Builder::textures()
{
    Textures textures(host);
    map<string, Group> groups;
    for (auto &entry : scene.materials) {
        auto &mat = entry.second;
        if (mat.source.empty())
            textures.add(mat);
        else
            groups[mat.source].materials.push_back(&mat);
    }
    report(host, 60);
    Json refs = scene.refs;
    tally("placed props, pickups and outfits", refs.size(), 4096);
    check(refs.size() <= 4096, "more than 4,096 placed props, pickups and outfits");
    {
        for (auto &entry : lib.paths) {
            Node *n = entry.second;
            if ((n->type == 0x100428 && entry.first.find("alllevels/equipment.zip") != string::npos) ||
                (n->type == 0x100446 && starts(n->name, "Clothbundles!")))
                scene.imported[n->name] = nullptr;
        }
    }
    for (size_t i = 0; i < refs.size(); i++) {
        auto ref = refs.item(i);
        string kind = ref["kind"].str();
        check(kind == "prop" || kind == "outfit" || kind == "pickup", "unknown object reference");
        groups[ref["mission"].str()].requests.push_back({ ref, nullptr });
    }
    for (auto &entry : scene.objects) {
        Json ref = entry.second.extra["appearance"];
        if (!ref)
            continue;
        check(ref["kind"].str() == "actor", "invalid actor reference");
        groups[ref["mission"].str()].requests.push_back({ ref, &entry.second.appearance });
    }
    size_t i = 0;
    for (auto &entry : groups) {
        Importer importer(*this, textures, entry.first);
        Group &group = entry.second;
        for (auto mat : group.materials) {
            mat->id = importer.surfaced(importer.texture(mat->texture), mat->surface);
            check(mat->id && mat->id < 2048, "missing installed texture");
        }
        if (!group.requests.empty())
            importer.import(group.requests);
        report(host, 60 + 25 * (++i) / groups.size());
    }
    if (host.picture)
        photographs(host, lib, prim, textures);
    textures.finish(host);
}
} // namespace World
