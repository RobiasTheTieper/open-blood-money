#include "reader.h"
#include <exception>

namespace World {
static Control actorController(Library &lib, Node *cast, const string &role)
{
    const map<string, int> roles = {
        { "civilian", 0 }, { "guard", 1 }, { "vip", 2 }, { "target", 3 }, { "police", 5 }, { "optional_target", 6 }
    };
    auto integer = [](int v) { return tag(1) + word(1) + i32(v) + tag(124); };
    check(roles.count(role), "unknown actor role");
    bool security = role == "guard" || role == "police";
    Bytes args = integer(1) + integer(0) + integer(roles.at(role)) + lib.token("");
    args += integer(security ? 2 : 0) + integer(0) + integer(!security);
    if (security) {
        Node *item =
            lib.find(cast->path + "\\AllLevels/equipment.zip\\AllLevels/weapons.zip\\Weapons\\Guns\\Gun_HKusp_01");
        args += lib.token(item->path) + integer(1) + integer(0);
    }
    return { "ScriptC",
        tag(2) + lib.token(security ? "alllevels\\armed" : "alllevels\\civilian") + args + tag(125) + endObject() };
}
// Characters take their light from the lamps around them. The direction of
// the strongest one also throws their shadow.
struct Mood {
    Vec direction, lamps = {};
    bool lit = false;
    // The game's own colours suit a room with two 47 candela lamps in a warm
    // white. Brighter, dimmer and tinted rooms move away from those.
    uint32 tinted(uint32 color, const Vec &usual) const
    {
        uint32 result = color & 0xff000000;
        for (int k = 0; k < 3; k++) {
            int shift = 16 - 8 * k; // Red is the highest byte.
            double scale = lit ? std::max(.6, std::min(1.6, .55 + .45 * lamps[k] / usual[k])) : 1;
            result |= uint32(std::min(255., (color >> shift & 255) * scale)) << shift;
        }
        return result;
    }
};
static Bytes halves(uint32 color)
{
    return f32((color >> 16 & 255) * .5) + f32((color >> 8 & 255) * .5) + f32((color & 255) * .5);
}
static Mood mood(const Scene &scene, int room)
{
    Mood m;
    m.direction = scene.shadowAxis;
    auto &boxes = scene.rooms.list[room].boxes;
    if (boxes.empty() || scene.lamps.empty())
        return m;
    m.lit = true;
    double best = 0;
    for (auto &b : boxes) {
        Vec eye = b.center();
        eye[1] = std::min(b.lo[1] + 150, eye[1]);
        for (auto &l : scene.lamps) {
            if (l.beside != room)
                continue;
            Vec d = eye - l.pos;
            double k = std::min(1., l.intensity * 100 / (10000 + dot(d, d)));
            m.lamps = m.lamps + l.color * (k / boxes.size());
            if (k <= best)
                continue;
            best = k;
            // A lamp overhead would leave faces dark, so keep it to the side.
            double flat = sqrt(d[0] * d[0] + d[2] * d[2]);
            Vec side = flat > 50 ? Vec{ d[0] / flat, 0, d[2] / flat } : Vec{ .8, 0, .6 };
            double pitch = std::max(.7, std::min(.85, -d[1] / std::max(1., length(d))));
            m.direction = side * sqrt(1 - pitch * pitch) + Vec{ 0, -pitch, 0 };
        }
    }
    return m;
}
// The volumes' rooms, their openings and everything that stays in place.
// What each room draws and opens into, for tools/port/level.py.
static void roomReport(Scene &scene, const vector<size_t> &counts)
{
    auto &rooms = scene.rooms;
    for (size_t i = 0; i < rooms.list.size(); i++) {
        map<string, int> materials, exits;
        for (auto &m : scene.meshes) {
            auto &seen = rooms.sets[m.rooms];
            if (std::find(seen.begin(), seen.end(), int(i)) != seen.end())
                ++materials[m.mat->name.empty() ? "installed props" : m.mat->name];
        }
        for (auto &e : rooms.list[i].exits)
            ++exits[rooms.list[e.room].name];
        string text = "world: room " + rooms.list[i].name + ": " + decimal(counts[i]) + " batches";
        for (auto &m : materials)
            text += (&m == &*materials.begin() ? " (" : ", ") + m.first + " " + decimal(m.second);
        text += materials.empty() ? "" : ")";
        for (auto &e : exits)
            text += (&e == &*exits.begin() ? "; opens into " : ", ") + e.first +
                (e.second > 1 ? " x" + decimal(e.second) : string());
        SDL_Log("%s", text.c_str());
    }
}
// Windows of one kind in one room share the shapes of their pieces.
static void breakable(Pane &pane, map<string, const Pane *> &known)
{
    Vec origin = pane.triangles[0][0].pos;
    Bytes key = packed(pane.mat) + word(pane.rooms);
    for (auto &t : pane.triangles)
        for (auto &v : t) {
            for (int i = 0; i < 3; i++)
                key += word(int32(floor((v.pos[i] - origin[i]) * 10 + .5)));
            key += f32(v.u) + f32(v.v);
        }
    auto entry = known.emplace(key, &pane);
    if (entry.second) {
        pane.pieces = shatter(pane);
        return;
    }
    auto &twin = *entry.first->second;
    pane.pieces = twin.pieces;
    for (size_t i = 0; i < pane.pieces.size(); i++) {
        pane.pieces[i].like = &twin.pieces[i];
        pane.pieces[i].pivot = twin.pieces[i].pivot + origin - twin.triangles[0][0].pos;
    }
}
void Builder::rooms(Node &root)
{
    auto &rooms = scene.rooms;
    rooms.open();
    auto &list = rooms.list;
    vector<string> paths;
    vector<uint32> numbers;
    set<string> used;
    for (auto &r : list) {
        string name = r.name, base;
        for (char &c : name)
            if (c == '\\' || c == '/')
                c = '_';
        base = name;
        for (int n = 2; !used.insert(lower(name)).second; n++)
            name = base + "_" + decimal(n);
        bool outer = &r == &list[0];
        r.node = lib.node(name, 0x100021, 0x7200000, {});
        paths.push_back(outer ? name : paths[r.parent] + "\\" + name);
        numbers.push_back(at(r.node->record, 48));
        (outer ? root : *list[r.parent].node).insert(r.node);
    }
    map<string, int> parts;
    map<string, vector<std::pair<Mesh *, string> > > panes;
    vector<map<int, vector<uint32> > > shared(list.size());
    vector<size_t> counts(list.size());
    int meshIndex = 0;
    for (auto &m : scene.meshes) {
        // The engine knows a railing by its name.
        string name = (m.railing ? "Railing" : "Mesh") + decimal(++meshIndex);
        uint32 flags = m.solid ? 0x20080 | m.blocks : 0x20082;
        if (!m.moving.empty()) {
            name = (m.hinged ? "Leaf_" : "Panel_") + m.moving + "_" + decimal(++parts[m.moving]);
            flags |= 0x40000;
            auto &box = scene.movers.at(m.moving);
            // A sliding panel may go as far as it is wide.
            m.rooms = rooms.near(box, m.hinged || scene.lifts.count(m.moving) ? 40 : 40 + 2 * box.extent());
        }
        auto &seen = rooms.sets[m.rooms];
        if (!m.pane.empty()) {
            // Scripts find a pane by the name it has in the level.
            name = m.pane;
            for (char &c : name)
                if (c == '\\' || c == '/')
                    c = '_';
            auto &whole = panes[m.pane];
            if (!whole.empty())
                name += "_" + decimal(whole.size() + 1);
            whole.push_back({ &m, "ROOT\\" + paths[seen[0]] + "\\" + name });
            flags |= 0x200000;
        }
        m.node = list[seen[0]].node->insert(lib.node(name, 0x200002, flags, {}));
        ++counts[seen[0]];
        for (size_t i = 1; i < seen.size(); i++) {
            shared[seen[i]][seen[0]].push_back(at(m.node->record, 48));
            ++counts[seen[i]];
        }
    }
    map<string, const Pane *> known;
    for (auto &entry : panes) {
        Pane &pane = scene.panes.at(entry.first);
        Subject subject("node", entry.first.c_str());
        check(!pane.triangles.empty(), "a breakable object needs a visible mesh");
        check(std::any_of(entry.second.begin(), entry.second.end(), [](const std::pair<Mesh *, string> &part) { return part.first->solid; }),
            "a breakable object needs collision");
        breakable(pane, known);
        int room = rooms.sets[pane.rooms][0];
        string name = entry.second[0].second.substr(entry.second[0].second.rfind('\\') + 1) + "_Pieces";
        Node *pieces = list[room].node->insert(lib.group(name));
        int index = 0;
        for (auto &m : pane.pieces)
            m.node = pieces->insert(lib.node("Piece" + decimal(++index), 0x200002, 0x220082, {}));
        for (auto &part : entry.second) {
            if (!part.first->solid)
                continue;
            Bytes shatter = tag(2) + lib.token("ROOT\\" + paths[room] + "\\" + name) + count(entry.second.size());
            for (auto &other : entry.second)
                shatter += lib.token(other.second);
            // Nothing stays behind, it has no sounds of its own, a hit needs
            // some force, shots break it and old pieces make way for new ones.
            shatter += count(0) + flag(false) + i32(0) + i32(0) + i32(0) + real(50) + flag(true) + flag(false) + flag(true) + endObject();
            part.first->node->controls = { { "Shatter", shatter } };
        }
    }
    if (SDL_getenv("OPENBLOOD_WORLD_ROOMS"))
        roomReport(scene, counts);
    size_t openings = 0, fullest = 0;
    for (size_t i = 0; i < list.size(); i++) {
        auto &r = list[i];
        openings += r.exits.size();
        if (counts[i] > counts[fullest])
            fullest = i;
        tally("mesh batches in one room", counts[i], 4000);
        if (counts[i] > 4000)
            throw "room " + r.name + " holds " + decimal(counts[i]) + " mesh batches of at most 4000. Add room volumes " +
                "or use fewer materials";
        auto light = mood(scene, i);
        double x = light.direction[0], y = light.direction[1], z = light.direction[2], h = sqrt(x * x + z * z);
        Vec basis[] = { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } };
        if (h >= 1e-6) {
            basis[0] = light.direction;
            basis[1] = { -y * x / h, h, -y * z / h };
            basis[2] = { z / h, 0, -x / h };
        }
        const Vec warm = { .145, .112, .074 }, grey = { .11, .11, .11 };
        Vec centre = { 0, 320, 0 };
        if (!r.boxes.empty()) {
            centre = r.boxes[0].center();
            centre[1] = r.boxes[0].hi[1] - 50;
        }
        for (bool sun : { false, true }) {
            uint32 front = light.tinted(sun ? 0xff8d7a65 : 0xff424242, sun ? warm : grey);
            // Baked walls carry the light that bounces between them. People
            // take the same from the side that faces away from the lamps.
            uint32 back = light.tinted(sun ? (scene.baked ? 0xff6a5d4e : 0xff3f372d) : 0xff282828, sun ? warm : grey);
            // Characters read the packed colours, props and the marks on walls
            // the same ones as floats at half strength.
            uint32 handle = prim.add(zeros(2) + tag(12) + zeros(9) + word(3) + word(front) + f32(1) + zeros(4) + word(sun ? 0xff888888 : 0) +
                word(back) + zeros(4) + halves(back) + halves(front));
            Bytes props = lib.common(centre, 0, handle, sun ? basis : nullptr) + flag(false) + count(0) + count(0) +
                flag(true) + flag(sun) + flag(sun) + flag(true) + i32(0) + i32(0) + i32(0) + i32(0) + endObject();
            r.lights.push_back(r.node->insert(
                lib.node(sun ? "_env_character" : "_env_ambient", 0x80000d, sun ? 0x10080 : 0x80, props, handle)));
        }
        // Openings and shared scenery live in the static buffer.
        lib.names = align(std::move(lib.names));
        uint32 exits = lib.names.size();
        lib.names += align(rooms.records(i, numbers));
        uint32 neighbours = lib.names.size(), offset = 12 * shared[i].size();
        check(shared[i].size() < 256, "too many rooms share one surface");
        Bytes refs;
        for (auto &s : shared[i]) {
            lib.names += word(numbers[s.first]) + word(s.second.size()) + word(offset + refs.size());
            for (uint32 nr : s.second)
                refs += word(nr);
        }
        lib.names = align(lib.names + refs);
        r.node->props = lib.common() + real(1) + flag(true) + flag(true) + flag(false) + flag(false) + flag(true) +
            i32(r.exits.size()) + tag(7) + tag(shared[i].size()) + i32(0) + lib.token("eNormal", 14) +
            lib.token("eUNDEFINED", 14) + count(0) + flag(false) + flag(false) + i32(r.exits.empty() ? 0 : exits) +
            i32(shared[i].empty() ? 0 : neighbours) + lib.token("ROOT\\" + paths[i] + "\\_env_ambient") +
            vectorProperty({}) + endObject();
    }
    SDL_Log("world: budget %zu rooms, %zu openings, %zu mesh batches (%zu of 4000 in %s)", list.size() - 1,
        openings / 2, scene.meshes.size(), counts[fullest], list[fullest].name.c_str());
}
// The pages of the pause map lie outside the room tree, so nobody is ever in one.
void Builder::maps(Node &root)
{
    if (!hasMap)
        scene.storeys.clear();
    else
        plan(scene);
    for (auto &s : scene.storeys) {
        // CIngameMap::FindMapGroup reads the height from the name.
        s.node = root.insert(lib.node("Map_" + decimal(int(floor(s.base + .5))), 0x100021, 0x7200000,
            lib.common() + real(1) + flag(true) + flag(true) + flag(false) + flag(false) + flag(true) + i32(0) + tag(7) +
                tag(0) + i32(0) + lib.token("eNormal", 14) + lib.token("eUNDEFINED", 14) + count(0) + flag(false) +
                flag(false) + i32(0) + i32(0) + lib.token("") + vectorProperty({}) + endObject()));
        s.node->controls = { { "MapGroup",
            tag(2) + lib.token(s.name) + lib.token("ROOT\\" + scene.rooms.list[0].node->name) + endObject() } };
        int index = 0;
        for (auto &m : s.meshes)
            m.node = s.node->insert(lib.node((m.fittings ? "PlanFittings" : "Plan") + decimal(++index), 0x200002, 0x20082, {}));
    }
}
// Only named shared resources are inherited. Campaign controllers, scripts
// and mission roots must stay in their original scenes.
void Builder::instantiate()
{
    Node root;
    root.name = "ROOT";
    root.props = lib.root->props;
    auto token = [&](const string &s, int k = 12) { return lib.token(s, k); };
    rooms(root);
    maps(root);
    Node *level = root.insert(lib.group("Level"));
    Node *cast = lib.find("root\\m01/m01_characters.zip");
    Node *shared = root.insert(lib.group(cast->name));
    auto &start = scene.objects.at("start");
    for (auto n : cast->children) {
        if (starts(n->name, "Clothbundles!") || n->name == "AllLevels/equipment.zip")
            shared->insert(n);
        else if (n->name == "AllLevels/herosetup_openjacket.zip") {
            shared->insert(n);
            for (auto hero : n->children)
                moveNode(hero, start.pos, start.yaw + 180);
        }
    }
    for (size_t i = 0; i < scene.refs.size(); i++) {
        auto &n = scene.imported[scene.refs.item(i)["name"].str()];
        if (n) {
            shared->insert(n);
            n = nullptr;
        }
    }
    // The clothes of the people from other missions.
    for (auto &entry : scene.imported)
        if (entry.second) {
            shared->insert(entry.second);
            entry.second = nullptr;
        }
    for (auto n : lib.root->children) {
        const string &s = n->name;
        if ((host.picture && s == "M01/M01_Briefing.zip") || s == "AllLevels/mainsceneincludes.zip" || s == "TrackLinkObjects" || s == "ZParticleController" ||
            (starts(s, "CloneGroup_") && !starts(s, "CloneGroup_M01/")))
            root.insert(n);
    }
    auto box = [&](string name, Vec p, int size) {
        return level->insert(lib.node(name, 0x2000e1, 0x200000,
            lib.common(p) + flag(false) + real(size) + real(size) + real(size) + endObject()));
    };
    box("Interaction", {}, 10);
    auto controller = box("Controller", {}, 10);
    controller->controls = { { "ModWorld", tag(2) + token("") + endObject() },
        { "ScriptC", tag(2) + token("alllevels\\levelcontrol") + tag(125) + endObject() } };
    for (auto &entry : scene.objects) {
        if (!starts(entry.first, "object_") || entry.first.size() == 7)
            continue;
        auto &o = entry.second;
        string name = entry.first.substr(7);
        Json door = o.extra["door"];
        if (name == "Exit" || starts(name, "Exit_")) {
            // The size counts from the middle, and 47 reaches almost a metre further.
            auto exit = box(name, o.pos, 100);
            Bytes action = tag(2) + token("//alllevels/actions/escape") + flag(true);
            action += token("AT_GENERIC", 14);
            action += token("OBMWorldEscape");
            action += token("ROOT\\Level\\Controller") + i32(0) + i32(0) + flag(false);
            action += token("ActionHide");
            action += token("ActionShow");
            action += token("") + endObject();
            exit->controls = {
                { "Action", action }, { "MapObject", tag(2) + token("ExitPoint", 14) + flag(true) + endObject() }
            };
        } else if (door && starts(name, "Door_") && name.size() > 5 &&
            name.find_first_not_of("0123456789abcdefABCDEF", 5) == string::npos) {
            double w = door["width"].number(), h = door["height"].number();
            check(w > 0 && w <= 10000 && h > 0 && h <= 10000 && bool(door["angle"]), "invalid door dimensions");
            Bytes pose = lib.common(o.pos + Vec{ 0, h / 2, 0 }, door["angle"].number() + 90);
            o.controller = level->insert(
                lib.node(name, 0x2000e1, 0x200000, pose + flag(false) + real(w) + real(h) + real(12) + endObject()));
        } else
            level->insert(
                lib.node(name, 0x200002, 0x200000, lib.common(o.pos, o.yaw + 180) + flag(false) + endObject()));
    }
    const map<string, string> actors = { { "worker", "Civilians!Workers!LoadingYardWorkers!LoadingYardWorker_02" },
        { "target_don", "Special_characters!DonChilean" }, { "target_agent", "Special_characters!MovieStarAgent" },
        { "target_son", "Special_characters!DonChileanSon" },
        { "guard_patrol", "Guards!Hacienda1stFloor!Guard_Patrol_Hallway" },
        { "guard_hallway", "Guards!Hacienda1stFloor!Guard_Patrol_Hallway" } };
    for (auto &entry : scene.objects) {
        if (!starts(entry.first, "actor_") || entry.first.size() == 6)
            continue;
        auto &o = entry.second;
        Subject subject("node", entry.first.c_str());
        string kind = o.extra["type"].str("worker");
        check(actors.count(kind), "unknown actor type");
        auto src = lib.find(cast->path + "\\Characters!" + actors.at(kind));
        auto a = level->insert(lib.clone(src, entry.first.substr(6)));
        moveNode(a, o.pos, o.yaw + 180);
        auto ground = a->insert(lib.clone(src->first(), "Ground", 0x10000));
        moveNode(ground, {});
        if (o.appearance.handle) {
            appearance(ground, o.appearance);
            // Whoever has no outfit of their own keeps their clothes.
            string outfit = o.appearance.outfit.empty() ? "" : "ROOT\\" + cast->name + "\\" + o.appearance.outfit;
            eachString(ground->props, [&](size_t k) {
                auto it = lib.paths.find(lower(lib.strings.at(at(ground->props, k))));
                if (it != lib.paths.end() && it->second->type == 0x100446)
                    put(ground->props, k, at(lib.token(outfit), 1));
            });
        }
        if (o.extra["role"])
            ground->controls = { actorController(lib, cast, o.extra["role"].str()) };
    }
    IdMap remap = { { 1, 1 } };
    Bytes counters = assign(&root, false), names;
    vector<int> graph;
    auto &list = scene.rooms.list;
    auto visit = [&](auto &self, Node *n, const string &path) -> void {
        if (n->source)
            remap[n->source] = n->ref;
        if (n->type == 0x100021) {
            names += path + '\0' + word(graph.size());
            graph.push_back(-1);
            for (size_t i = 0; i < list.size(); i++)
                if (list[i].node == n)
                    graph.back() = i;
        }
        for (auto c : n->children)
            self(self, c, path.empty() ? c->name : path + "\\" + c->name);
    };
    visit(visit, &root, "");
    supply(host, "SGP", scene.rooms.soundGraph(graph, names));
    report(host, 90);
    physics(&root, remap);
    report(host, 95);
    lib.serialize(host, &root, navigation(scene, host), remap, counters);
}

Subject *&Subject::current()
{
    static thread_local Subject *subject;
    return subject;
}
void fail(const char *message)
{
    static thread_local char text[512];
    size_t used = SDL_strlcpy(text, message, sizeof(text));
    for (Subject *s = Subject::current(); s && used < sizeof(text); s = s->outer)
        used += SDL_snprintf(text + used, sizeof(text) - used, ", %s %s", s->kind, s->name);
    throw static_cast<const char *>(text);
}
// The limits in the order in which the loader came to them.
struct Limit {
    const char *what;
    size_t amount, most;
};
static Limit s_limits[24];
static int s_limitCount;
void tally(const char *what, size_t amount, size_t most)
{
    int i = 0;
    while (i < s_limitCount && SDL_strcmp(s_limits[i].what, what))
        i++;
    if (i == s_limitCount) {
        if (i == SDL_arraysize(s_limits))
            return;
        s_limits[s_limitCount++] = { what, amount, most };
    }
    s_limits[i].amount = std::max(s_limits[i].amount, amount);
}
// A level that breaks a limit logs what it took of the ones before.
static void logLimits()
{
    string text;
    for (int i = 0; i < s_limitCount; i++)
        text += (i ? "; " : "") + string(s_limits[i].what) + " " + decimal(s_limits[i].amount) + " of " + decimal(s_limits[i].most);
    if (s_limitCount)
        SDL_Log("world: limits %s", text.c_str());
    s_limitCount = 0;
}
bool Build(const Host &host, const SModJson *document, const uint8 *binary, size_t size)
{
    s_limitCount = 0;
    struct AtTheEnd {
        ~AtTheEnd() { logLimits(); }
    } atTheEnd;
    try {
        report(host, 0);
        Builder builder(host);
        Json doc{ document };
        loadModel(host, builder.scene, doc, binary, size);
        // Neither the sky nor the pause map takes light from the level.
        auto &unlit = builder.scene.materials[MATERIAL_UNLIT];
        unlit.name = "sky";
        sky(builder.scene, doc["extras"]["obm_sky"]);
        builder.hasMap = doc["extras"]["obm_map"].boolean(true);
        report(host, 55);
        builder.textures();
        if (host.sky)
            host.sky(builder.scene.horizon, unlit.id);
        report(host, 85);
        builder.instantiate();
        report(host, 99);
        return true;
    } catch (const char *error) {
        return SDL_SetError("%s", error);
    } catch (const string &error) {
        return SDL_SetError("%s", error.c_str());
    } catch (const std::exception &error) {
        return SDL_SetError("invalid world: %s", error.what());
    }
}
} // namespace World
