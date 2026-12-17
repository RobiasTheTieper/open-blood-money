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
// Only named shared resources are inherited. Campaign controllers, scripts
// and mission roots must stay in their original scenes.
void Builder::instantiate()
{
    Node root;
    root.name = "ROOT";
    root.props = lib.root->props;
    auto token = [&](const string &s, int k = 12) { return lib.token(s, k); };
    Bytes props = lib.common() + real(1) + flag(true) + flag(true) + flag(false) + flag(false) + flag(true) + i32(0) +
        tag(7) + tag(0) + i32(0);
    props += token("eNormal", 14);
    props += token("eUNDEFINED", 14) + count(0) + flag(false) + flag(false) + i32(0) + i32(0);
    props += token("ROOT\\World\\_env_ambient") + vectorProperty({}) + endObject();
    Node *room = root.insert(lib.node("World", 0x100021, 0x7200000, props));
    map<string, int> parts;
    int meshIndex = 0;
    for (auto &m : scene.meshes) {
        string name = "Mesh" + std::to_string(++meshIndex);
        uint32 flags = m.solid ? 0x200f2 : 0x20082;
        if (!m.moving.empty()) {
            name = (m.hinged ? "Leaf_" : "Panel_") + m.moving + "_" + std::to_string(++parts[m.moving]);
            flags |= 0x40000;
        }
        m.node = room->insert(lib.node(name, 0x200002, flags, {}));
    }
    vector<Node *> lights;
    double x = scene.shadowAxis[0], y = scene.shadowAxis[1], z = scene.shadowAxis[2], h = sqrt(x * x + z * z);
    Vec basis[] = { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } };
    if (h >= 1e-6) {
        basis[0] = scene.shadowAxis;
        basis[1] = { -y * x / h, h, -y * z / h };
        basis[2] = { z / h, 0, -x / h };
    }
    for (bool sun : { false, true }) {
        uint32 handle = prim.add(zeros(2) + tag(12) + zeros(9) + word(3) + word(sun ? 0xff657a8d : 0xff424242) +
            f32(1) + zeros(4) + word(sun ? 0xff888888 : 0) + word(sun ? 0xff2d373f : 0xff282828) + zeros(28));
        Bytes light = lib.common({ 0, 320, 0 }, 0, handle, sun ? basis : nullptr) + flag(false) + count(0) + count(0) +
            flag(true) + flag(sun) + flag(sun) + flag(true) + i32(0) + i32(0) + i32(0) + i32(0) + endObject();
        lights.push_back(room->insert(
            lib.node(sun ? "_env_character" : "_env_ambient", 0x80000d, sun ? 0x10080 : 0x80, light, handle)));
    }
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
    for (auto n : lib.root->children) {
        const string &s = n->name;
        if (s == "AllLevels/mainsceneincludes.zip" || s == "TrackLinkObjects" || s == "ZParticleController" ||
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
        if (name == "Exit") {
            auto exit = box(name, o.pos, 200);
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
        string kind = o.extra["type"].str("worker");
        check(actors.count(kind), "unknown actor type");
        auto src = lib.find(cast->path + "\\Characters!" + actors.at(kind));
        auto a = level->insert(lib.clone(src, entry.first.substr(6)));
        moveNode(a, o.pos, o.yaw + 180);
        auto ground = a->insert(lib.clone(src->first(), "Ground", 0x10000));
        moveNode(ground, {});
        if (o.extra["appearance"])
            appearance(ground, o.appearance);
        if (o.extra["role"])
            ground->controls = { actorController(lib, cast, o.extra["role"].str()) };
    }
    IdMap remap = { { 1, 1 } };
    Bytes counters = assign(&root, false), names;
    uint32 rooms = 0;
    auto visit = [&](auto &self, Node *n, const string &path) -> void {
        if (n->source)
            remap[n->source] = n->ref;
        if (n->type == 0x100021)
            names += path + '\0' + word(rooms++);
        for (auto c : n->children)
            self(self, c, path.empty() ? c->name : path + "\\" + c->name);
    };
    visit(visit, &root, "");
    supply(host, "SGP", zeros(8) + word(rooms) + zeros(8 + rooms * 12) + names);
    report(host, 90);
    physics(&root, room, lights, remap);
    report(host, 95);
    lib.serialize(host, &root, navigation(scene, host), remap, counters);
}

bool Build(const Host &host, const SModJson *document, const uint8 *binary, size_t size)
{
    try {
        report(host, 0);
        Builder builder(host);
        loadModel(host, builder.scene, { document }, binary, size);
        report(host, 55);
        builder.textures();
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
