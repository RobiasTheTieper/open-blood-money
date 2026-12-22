#include "engine/mods/_sdl/lua/bindings.h"
// Public mission helpers and event adapters. Mission definitions, callbacks
// and observable fields remain regular Lua values owned by the mod.
#include "engine/mods/_sdl/modfront.h"
#include "engine/mods/_sdl/modlualibrary.h"
#include <ctype.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>

namespace {
using namespace ModLibrary;
constexpr int MaxTargets = 8, MaxObjectives = 6, TargetSlots = 6;

void message(lua_State *L, const char *level, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    lua_pushvfstring(L, fmt, args);
    va_end(args);
    Value text = Value::top(L);
    lua_pushfstring(L, "mission: %s", lua_tostring(L, text.index));
    auto line = Value::top(L);
    obm(L)[level].run(line);
}
bool equalName(Value a, Value b)
{
    const char *x = a ? a.text() : "", *y = b ? b.text() : "";
    while (*x && *y) {
        if (tolower((unsigned char)*x++) != tolower((unsigned char)*y++))
            return false;
    }
    return *x == *y;
}
Value list(Value v)
{
    if (!v)
        return Value::table(v.L);
    if (v.type() == LUA_TTABLE) {
        if (v.item(1).type() != LUA_TNIL)
            return v;
        lua_pushnil(v.L);
        if (!lua_next(v.L, v.index))
            return v;
        lua_pop(v.L, 2);
    }
    auto result = Value::table(v.L);
    result.set(1, v);
    return result;
}
Value actor(Value name)
{
    if (name.type() == LUA_TNUMBER)
        return name;
    auto L = name.L;
    auto world = obm(L)["world"], actors = world["actors"].call();
    int base = lua_gettop(L);
    for (int i = 1; i <= actors.length(); i++) {
        auto a = actors.item(i);
        if (equalName(a["name"], name))
            return a["ref"];
        lua_settop(L, base);
    }
    auto ref = world["ref"].call(name);
    if (ref && world["actor"].call(ref))
        return ref;
    if (name.type() == LUA_TSTRING && strchr(lua_tostring(L, name.index), '\\')) {
        lua_pushfstring(L, "%s\\Ground", lua_tostring(L, name.index));
        auto path = Value::top(L);
        ref = world["ref"].call(path);
        if (ref && world["actor"].call(ref))
            return ref;
    }
    return Value::nil(L);
}
Value object(Value name)
{
    if (name.type() == LUA_TNUMBER)
        return name;
    if (!name || name.is(""))
        return Value::nil(name.L);
    return obm(name.L)["world"]["ref"].call(name);
}
Value directory(lua_State *L)
{
    Value file = obm(L)["level"]["info"].call()["mission"];
    const char *path = file ? file.text() : "", *end = strrchr(path, '/');
    lua_pushlstring(L, path, end ? size_t(end - path) : 0);
    return Value::top(L);
}
Value play(Value sound)
{
    auto L = sound.L;
    auto api = obm(L);
    if (sound.type() == LUA_TSTRING) {
        auto t = Value::table(L);
        t.set("file", sound);
        sound = t;
    }
    auto at = sound["at"], ref = at ? object(at) : Value::nil(L);
    if (auto scene = sound["scene"]) {
        auto source =
            ref ? api["api"]["Audio__Playsound3D"].call(scene, ref) : api["api"]["Audio__Playsound2D"].call(scene);
        char text[96];
        snprintf(text, sizeof text, "scene sound %x started as %x", unsigned(lua_tointeger(L, scene.index)),
            unsigned(lua_tointeger(L, source.index)));
        message(L, "log", "%s", text);
        return source;
    }
    Value x = Value::nil(L), y = x, z = x, file = sound["file"];
    if (at) {
        if (ref) {
            x = api["world"]["get_pos"].callN(3, ref);
            y = Value(L, x.index + 1);
            z = Value(L, x.index + 2);
        }
        if (!x)
            message(L, "warn", "no object %s to play %s at", at.text(), file.text());
    } else if (auto pos = sound["pos"]) {
        x = pos.item(1);
        y = pos.item(2);
        z = pos.item(3);
    }
    auto dir = directory(L), audio = api["audio"];
    const char *name = luaL_checkstring(L, file.index);
    for (int i = dir.is("") ? 1 : 0; i < 2; i++) {
        const char *path = i ? name : lua_pushfstring(L, "%s/%s", dir.text(), name);
        double volume = sound["volume"].number(x ? 1 : .85);
        bool loop = bool(sound["loop"]);
        auto ok = x ? audio["play_3d"].call(path, x, y, z, sound["range"].number(2500), volume, loop)
                    : audio["play"].call(path, volume, loop);
        if (ok) {
            if (x) {
                char pos[128];
                snprintf(pos, sizeof pos, "%.0f %.0f %.0f", x.number(), y.number(), z.number());
                message(L, "log", "sound %s started at %s", path, pos);
            } else
                message(L, "log", "sound %s started", path);
            lua_pushboolean(L, 1);
            return Value::top(L);
        }
    }
    message(L, "warn", "sound %s not found", name);
    lua_pushboolean(L, 0);
    return Value::top(L);
}
void say(Value text, const char *kind, double seconds)
{
    auto L = text.L;
    const char *s = text.text();
    auto api = obm(L);
    if (!strcmp(kind, "subtitle"))
        api["api"]["Hm3Gui__Displaysubtitletimed"].run(s, seconds);
    else
        api["mission"][!strcmp(kind, "warning") ? "show_warning" : "show_info"].run(s);
    message(L, "log", "text (%s): %s", kind, s);
}
int missionActor(lua_State *L)
{
    return actor(Value::arg(L, 1)).result();
}
int missionObject(lua_State *L)
{
    return object(Value::arg(L, 1)).result();
}
int missionDir(lua_State *L)
{
    return directory(L).result();
}
int missionPlay(lua_State *L)
{
    return play(Value::arg(L, 1)).result();
}
int missionSay(lua_State *L)
{
    lua_settop(L, 3);
    say(Value(L, 1), luaL_optstring(L, 2, "info"), luaL_optnumber(L, 3, 4));
    return 0;
}
Value formatText(Value text, Value ctx)
{
    auto L = text.L;
    size_t len;
    const char *s = luaL_checklstring(L, text.index, &len);
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    for (size_t i = 0; i < len;) {
        if (s[i] == '{') {
            size_t j = i + 1;
            while (j < len && isalnum((unsigned char)s[j]))
                ++j;
            if (j > i + 1 && j < len && s[j] == '}') {
                int base = lua_gettop(L);
                lua_pushlstring(L, s + i + 1, j - i - 1);
                Value key = Value::top(L), value = ctx.get(key);
                if (value.type() != LUA_TNIL) {
                    luaL_tolstring(L, value.index, nullptr);
                    lua_replace(L, base + 1);
                    lua_settop(L, base + 1);
                    luaL_addvalue(&b);
                } else {
                    lua_settop(L, base);
                    luaL_addlstring(&b, s + i, j + 1 - i);
                }
                i = j + 1;
                continue;
            }
        }
        luaL_addchar(&b, s[i++]);
    }
    luaL_pushresult(&b);
    return Value::top(L);
}
void act(Value m, Value action, Value ctx, int depth = 0)
{
    if (!action)
        return;
    auto L = m.L;
    if (depth >= 64)
        luaL_error(L, "mission actions nested too deeply");
    if (action.type() == LUA_TFUNCTION)
        return action.run(m, ctx);
    luaL_checktype(L, action.index, LUA_TTABLE);
    if (action.item(1).type() != LUA_TNIL) {
        action.each([&](Value a, int) { act(m, a, ctx, depth + 1); });
        return;
    }
    if (auto text = action["text"])
        say(formatText(text, ctx), "info", 4);
    if (auto warning = action["warning"])
        say(formatText(warning, ctx), "warning", 4);
    if (auto subtitle = action["subtitle"])
        say(formatText(subtitle, ctx), "subtitle", action["seconds"].number(4));
    if (auto sound = action["sound"])
        play(sound);
    if (auto objective = action["objective"])
        m.method("complete_objective", objective);
    list(action["send"]).each([&](Value send, int) {
        auto to = send["to"], msg = send["msg"], ref = object(to);
        if (ref)
            obm(L)["scripts"]["send"].run(ref, msg);
        message(L, "log", "sent %s to %s", msg.text(), to.text());
    });
    if (auto run = action["run"])
        run.run(m, ctx);
    if (auto fail = action["fail"])
        m.method("fail", fail.type() == LUA_TSTRING ? fail : Value::nil(L));
    if (action["complete"])
        m.method("complete");
}

int active(lua_State *L)
{
    auto def = Value(L, 1)["def"], api = obm(L);
    if (def["level"] && !equalName(api["level"]["active"].call(), def["level"]))
        return boolean(L, false);
    if (def["scene"] && !equalName(api["scene"]["name"].call(), def["scene"]))
        return boolean(L, false);
    return boolean(L, true);
}
int objective(Value v, int fallback = 0)
{
    if (!v && fallback > 0 && fallback <= MaxObjectives)
        return fallback;
    double n = lua_tonumber(v.L, v.index);
    if (v.type() != LUA_TNUMBER || !(n >= 1 && n <= MaxObjectives && n == floor(n)))
        luaL_error(v.L, "an objective number 1 to %d expected", MaxObjectives);
    return int(n);
}
int completeObjective(lua_State *L)
{
    lua_settop(L, 2);
    int n = objective(Value(L, 2));
    auto done = Value(L, 1)["objectives_done"];
    if (done.item(n))
        return 0;
    obm(L)["mission"]["complete_objective"].run(n, true);
    done.set(n, true);
    message(L, "log", "objective %d complete", n);
    return 0;
}
int complete(lua_State *L)
{
    Value m(L, 1);
    if (!m["ended"]) {
        obm(L)["mission"]["complete"].run();
        m.set("ended", true);
        m.set("state", "complete");
        message(L, "log", "mission complete");
    }
    return 0;
}
int fail(lua_State *L)
{
    lua_settop(L, 2);
    Value m(L, 1), reason(L, 2);
    if (!m["ended"]) {
        obm(L)["mission"]["fail"].run(reason);
        m.set("ended", true);
        m.set("state", "failed");
        message(L, "log", "mission failed (%s)", reason ? reason.text() : "Mission Failed");
    }
    return 0;
}
int sendExits(lua_State *L)
{
    lua_settop(L, 2);
    Value m(L, 1), msg(L, 2);
    m["exits"].each([&](Value ref, int) { obm(L)["scripts"]["send"].run(ref, msg); });
    return 0;
}
int showExits(lua_State *L)
{
    Value m(L, 1);
    if (m["ended"] || m["escaped"] || m["exits_shown"])
        return 0;
    m.set("exits_shown", true);
    m.method("send_exits", "ActionShow");
    message(L, "log", "exits shown (%d)", m["exits"].length());
    return 0;
}
int remaining(lua_State *L)
{
    int count = 0;
    Value(L, 1)["targets"].each([&](Value t, int) {
        if (!t["dead"])
            ++count;
    });
    lua_pushinteger(L, count);
    return 1;
}
int checkTargets(lua_State *L)
{
    Value m(L, 1), targets = m["targets"];
    if (m["ended"] || m["escaped"])
        return boolean(L, false);
    targets.each([&](Value t, int) {
        if (!t["dead"])
            return;
        bool all = true;
        targets.each([&](Value other, int) {
            if (other["objective"].same(t["objective"]) && !other["dead"])
                all = false;
        });
        if (all)
            m.method("complete_objective", t["objective"]);
    });
    if (targets.length() && m.method("remaining").number() == 0 && !m["all_dead"]) {
        m.set("all_dead", true);
        auto exit = m["def"]["exit"];
        if (exit.isFalse())
            m.method("complete");
        else if (!exit["show"].is("never"))
            m.method("show_exits");
        return boolean(L, true);
    }
    return boolean(L, false);
}
// Inspect the whole definition before publishing state or touching level control.
int validateDefinition(Value def)
{
    auto L = def.L;
    luaL_checktype(L, def.index, LUA_TTABLE);
    auto exit = def["exit"], entries = list(def["targets"]);
    // Validate every slot before changing level control or marking the mission started.
    if (entries.length() > MaxTargets)
        return luaL_error(L, "a mission has at most %d targets", MaxTargets);
    int last = 0;
    entries.each([&](Value entry, int i) {
        auto id = entry;
        if (entry.type() == LUA_TTABLE)
            id = entry["actor"] ? entry["actor"] : entry["name"];
        if (!((id.type() == LUA_TSTRING && !id.is("")) || (lua_isinteger(L, id.index) && id.number() > 0)))
            luaL_error(L, "target %d needs an actor name or positive ref", i);
        int slot = objective(entry.type() == LUA_TTABLE ? entry["objective"] : Value::nil(L), i);
        if (slot > last)
            last = slot;
    });
    if (exit && exit.type() != LUA_TTABLE)
        luaL_error(L, "exit must be a table or false");
    auto show = exit["show"], radius = exit["radius"];
    if (show && !show.is("always") && !show.is("never") && !show.is("default"))
        luaL_error(L, "unknown exit visibility mode");
    if (radius.type() != LUA_TNIL && (radius.type() != LUA_TNUMBER || !(radius.number() > 0 && radius.number() < HUGE_VAL)))
        luaL_error(L, "exit radius must be positive and finite");
    int exitSlot = exit.isFalse() ? last + 1 : objective(exit["objective"], last + 1);
    list(def["optional"]).each([&](Value opt, int i) {
        objective(opt["objective"], exitSlot + i);
        auto kind = opt["type"], check = opt["check"];
        if (kind.type() != LUA_TNIL) {
            if (!kind.is("no_bodies_found") && !kind.is("no_witnesses") && !kind.is("suit_only"))
                luaL_error(L, "optional objective %d has unknown type %s", i, kind.text());
        } else if (check.type() != LUA_TFUNCTION)
            luaL_error(L, "optional objective %d needs a type or check function", i);
    });
    return exitSlot;
}

void resolveTargets(Value entries, Value targets, Value byRef)
{
    auto L = entries.L;

    entries.each([&](Value e, int i) {
        if (e.type() != LUA_TTABLE) {
            auto entry = Value::table(L);
            entry.set("name", e);
            e = entry;
        }
        auto name = e["name"];
        if (!name)
            name = e["actor"];
        auto ref = actor(e["actor"] ? e["actor"] : name), target = Value::table(L);
        target.set("index", i);
        target.set("name", name);
        target.set("ref", ref);
        target.set("objective", objective(e["objective"], i));
        target.set("on_killed", e["on_killed"]);
        targets.set(i, target);
        auto person = ref && ref.number() > 0 ? obm(L)["world"]["actor"].call(ref) : Value::nil(L);
        if (!person)
            luaL_error(L, "target %d (%s) not found", i, name.text());
        target.set("dead", bool(person["dead"]));
        if (auto previous = byRef.get(ref))
            luaL_error(L, "targets %d and %d refer to the same actor", int(previous["index"].number()), i);
        byRef.set(ref, target);
    });
}

int checkDefinition(lua_State *L)
{
    Value def(L, 1);
    validateDefinition(def);
    if (lua_toboolean(L, 2))
        resolveTargets(list(def["targets"]), Value::table(L), Value::table(L));
    return 0;
}

int validate(lua_State *L)
{
    lua_settop(L, 2);
    obm(L).push();
    lua_pushcclosure(L, checkDefinition, 1);
    lua_insert(L, 1);
    if (lua_pcall(L, 2, 0, 0) == LUA_OK)
        return boolean(L, true);
    lua_pushboolean(L, 0);
    lua_insert(L, -2);
    return 2;
}

// What a save keeps of a running mission. Tables of numbered entries become
// lists: JSON has no sparse arrays.
constexpr const char *KeptLists[] = { "objectives_done", "rooms_done", "times_done" };
constexpr const char *KeptFields[] = { "time", "bodies", "room", "exits_shown", "all_dead", "escaped", "data" };

Value progress(Value m)
{
    auto L = m.L;
    auto saved = Value::table(L);
    for (const char *name : KeptFields)
        saved.set(name, m[name]);
    for (const char *name : KeptLists) {
        auto entries = m[name], keys = Value::table(L);
        int count = 0;
        lua_pushnil(L);
        while (lua_next(L, entries.index)) {
            lua_pop(L, 1);
            keys.set(++count, Value::top(L));
        }
        saved.set(name, keys);
    }
    return saved;
}
void restore(Value m, Value saved)
{
    for (const char *name : KeptFields) {
        auto value = saved[name];
        if (value.type() != LUA_TNIL)
            m.set(name, value);
    }
    for (const char *name : KeptLists) {
        auto entries = m[name];
        list(saved[name]).each([&](Value key, int) { entries.set(key, true); });
    }
    if (m["escaped"])
        m.set("state", "escaped");
}

Value mission(lua_State *L)
{
    return { L, lua_upvalueindex(2) };
}
// The mission starts once its briefing has been read.
int begin(lua_State *L)
{
    lua_settop(L, 0);
    auto m = mission(L);
    m.set("briefing", false);
    act(m, m["def"]["on"]["start"], Value::table(L));
    m.method("check_targets");
    return 0;
}
bool skipBriefing()
{
    const char *skip = getenv("OPENBLOOD_EDITOR_SKIP_BRIEFING");
    return skip && !strcmp(skip, "1");
}

// With the progress from a save, takes up the mission where it was.
int start(lua_State *L)
{
    lua_settop(L, 2);
    Value m(L, 1), saved(L, 2), def = m["def"], exit = def["exit"], api = obm(L);
    m.set("started", false);
    int exitSlot = validateDefinition(def);
    auto targets = Value::table(L), byRef = Value::table(L);
    resolveTargets(list(def["targets"]), targets, byRef);
    targets.each([&](Value target, int i) {
        auto ref = target["ref"];
        if (i <= TargetSlots) {
            if (auto set = api["mission"]["set_target"])
                set.run(ref, i);
            else
                api["api"]["Silevelcontrol__Settargetnum"].run(ref, i);
        }
    });
    m.set("exit_objective", exitSlot);
    m.set("state", "active");
    m.set("started", true);
    m.set("ended", false);
    m.set("escaped", false);
    m.set("exits_shown", false);
    m.set("all_dead", false);
    m.set("time", 0);
    m.set("poll", 0);
    m.set("room", Value::nil(L));
    m.set("bodies", 0);
    auto exits = Value::table(L);
    m.set("targets", targets);
    m.set("by_ref", byRef);
    m.set("objectives_done", Value::table(L));
    m.set("rooms_done", Value::table(L));
    m.set("times_done", Value::table(L));
    m.set("exits", exits);
    m.set("data", Value::table(L));
    if (saved)
        restore(m, saved);
    list(exit["objects"]).each([&](Value name, int) {
        if (auto ref = object(name))
            exits.set(exits.length() + 1, ref);
        else
            message(L, "warn", "exit %s not found", name.text());
    });
    bool shown = exit["show"].is("always") || m["exits_shown"];
    m.set("exits_shown", false);
    if (shown)
        m.method("show_exits");
    else if (!exit["show"].is("never"))
        m.method("send_exits", "ActionHide");
    message(L, "log", "%s: %d targets, exit objective %d, %d exits", saved ? "resumed" : "started", targets.length(), exitSlot, exits.length());
    // What the pause menu calls the objectives.
    ModFrontBuild(L, api.index, m.index, "mission");
    auto on = def["on"], resume = saved ? on["resume"] : Value::nil(L);
    // The game's own briefing was read before the level loaded.
    if (!saved && def["briefing"] && !skipBriefing() && !ModFrontUses(MOD_FRONT_BRIEFING)) {
        m.set("briefing", true);
        api["mission"]["briefing"].run(def["briefing"], closure(L, begin, m), m, true);
        return 0;
    }
    m.set("briefing", false);
    act(m, resume ? resume : on["start"], Value::table(L));
    m.method("check_targets");
    return 0;
}
int killed(lua_State *L)
{
    lua_settop(L, 2);
    Value m(L, 1), who(L, 2), def = m["def"], on = def["on"];
    bool table = who.type() == LUA_TTABLE;
    if (!m["started"] || m["ended"] || m["escaped"])
        return 0;
    auto ref = table ? who["ref"] : who;
    Value name = table ? who["name"] : Value::nil(L);
    if (!name) {
        ref.text();
        name = Value::top(L);
    }
    auto target = m["by_ref"].get(ref), ctx = Value::table(L);
    if (target) {
        if (target["dead"])
            return 0;
        target.set("dead", true);
        int total = m["targets"].length(), left = int(m.method("remaining").number());
        ctx.set("name", target["name"]);
        ctx.set("index", target["index"]);
        ctx.set("killed", total - left);
        ctx.set("total", total);
        ctx.set("remaining", left);
        message(L, "log", "target %d of %d down: %s (objective %d)", total - left, total, target["name"].text(),
            objective(target["objective"]));
        auto last = m.method("check_targets");
        act(m, target["on_killed"], ctx);
        act(m, on["target_killed"], ctx);
        if (last) {
            message(L, "log", "all targets down");
            act(m, on["all_targets_killed"], ctx);
        }
        return 0;
    }
    ctx.set("name", name);
    bool protect = false;
    list(def["fail"]["protect"]).each([&](Value p, int) {
        if (equalName(p, name))
            protect = true;
    });
    if (protect) {
        message(L, "log", "%s was protected", name.text());
        act(m, on["protected_killed"], ctx);
        m.method("fail", def["fail"]["reason"]);
    } else {
        ctx.set("ref", ref);
        act(m, on["actor_killed"], ctx);
    }
    return 0;
}
// Squared, from 47 to the three numbers that get_pos returns.
double distance(Value player, Value pos)
{
    if (!pos)
        return 1e30;
    double dx = player["x"].number() - pos.number(),
           dy = player["y"].number() - Value(pos.L, pos.index + 1).number(),
           dz = player["z"].number() - Value(pos.L, pos.index + 2).number();
    return dx * dx + dy * dy + dz * dz;
}
int performExit(lua_State *L)
{
    lua_settop(L, 2);
    Value m(L, 1), source(L, 2), api = obm(L);
    Value def = m["def"], exit = def["exit"];
    int slot = objective(m["exit_objective"]);
    list(def["optional"]).each([&](Value opt, int i) {
        auto stats = api["rating"]["live"].call(), type = opt["type"];
        int n = objective(opt["objective"], slot + i);
        bool ok = true;
        if (type.is("no_bodies_found"))
            ok = stats["bodies_found"].number() == 0;
        else if (type.is("no_witnesses"))
            ok = stats["witnesses"].number() == 0;
        else if (type.is("suit_only"))
            ok = !api["world"]["player"].call()["suit_only"].isFalse();
        else if (opt["check"])
            ok = bool(opt["check"].call(m));
        message(L, "log", "optional objective %d (%s): %s", n, type ? type.text() : "check", ok ? "met" : "missed");
        if (ok)
            m.method("complete_objective", n);
    });
    m.method("complete_objective", slot);
    api["api"]["Silevelcontrol__Remove_Existing_Eventcam"].run();
    auto ctx = Value::table(L);
    ctx.set("source", source);
    // The message does not say which exit sent it: 47 stands at that one.
    double nearest = 1e30;
    auto player = api["world"]["player"].call();
    list(exit["objects"]).each([&](Value name, int) {
        auto ref = object(name);
        double range = ref && player ? distance(player, api["world"]["get_pos"].callN(3, ref)) : nearest;
        if (range < nearest) {
            nearest = range;
            ctx.set("exit", name);
        }
    });
    act(m, def["on"]["exit"], ctx);
    if (m["ended"])
        return 0;
    auto sequence = exit["cutsequence"], cut = object(sequence);
    if (sequence && !cut)
        message(L, "warn", "no cut sequence %s", sequence.text());
    if (cut) {
        message(L, "log", "escape: objective %d complete, starting %s", slot, sequence.text());
        auto msg = exit["cutsequence_message"];
        auto send = api["scripts"]["send"];
        auto sent = msg ? send.call(cut, msg) : send.call(cut, "CutSequence_StartScene2");
        if (sent.isFalse())
            return luaL_error(L, "failed to start cut sequence %s", sequence.text());
    } else {
        message(L, "log", "escape: objective %d complete", slot);
        m.method("complete");
    }
    return 0;
}
int exitUsed(lua_State *L)
{
    lua_settop(L, 2);
    Value m(L, 1);
    if (!m["started"] || m["ended"] || m["escaped"] || m["state"].is("exiting") || m.method("remaining").number())
        return 0;
    // Block recursive exit messages. A failing script must leave a retryable exit.
    m.set("state", "exiting");
    obm(L).push();
    lua_pushcclosure(L, performExit, 1);
    m.push();
    lua_pushvalue(L, 2);
    if (lua_pcall(L, 2, 0, 0) != LUA_OK) {
        Value error = Value::top(L);
        if (!m["ended"])
            m.set("state", "active");
        error.push();
        return lua_error(L);
    }
    if (!m["state"].is("failed")) {
        m.set("escaped", true);
        if (!m["ended"])
            m.set("state", "escaped");
    }
    return 0;
}

int frame(lua_State *L)
{
    lua_settop(L, 2);
    Value m(L, 1), api = obm(L);
    if (m["ended"] || m["escaped"] || m["briefing"] || m["state"].is("exiting"))
        return 0;
    auto def = m["def"], on = def["on"];
    double dt = Value(L, 2).number(), time = m["time"].number() + dt;
    m.set("time", time);
    list(on["time"]).each([&](Value entry, int i) {
        if (m["ended"] || m["escaped"])
            return;
        auto done = m["times_done"];
        if (!done.item(i) && time >= entry["at"].number()) {
            done.set(i, true);
            auto ctx = Value::table(L);
            ctx.set("time", time);
            act(m, entry, ctx);
        }
    });
    if (m["ended"] || m["escaped"])
        return 0;
    auto limit = def["fail"]["time_limit"];
    if (limit && time >= limit.number()) {
        message(L, "log", "time limit %s s reached", limit.text());
        m.method("fail", def["fail"]["reason"]);
        return 0;
    }
    double poll = m["poll"].number() + dt;
    m.set("poll", poll < .25 ? poll : 0);
    if (poll < .25)
        return 0;
    auto player = api["world"]["player"].call();
    if (!player)
        return 0;
    auto room = player["room"];
    if (!room.same(m["room"])) {
        m.set("room", room);
        list(on["enter_room"]).each([&](Value entry, int i) {
            if (m["ended"] || m["escaped"])
                return;
            auto done = m["rooms_done"];
            if (equalName(entry["room"], room) && (entry["once"].isFalse() || !done.item(i))) {
                done.set(i, true);
                message(L, "log", "47 entered %s", room.text());
                auto ctx = Value::table(L);
                ctx.set("room", room);
                act(m, entry, ctx);
            }
        });
    }
    if (m["ended"] || m["escaped"])
        return 0;
    if (auto action = on["body_found"]) {
        auto found = api["rating"]["live"].call()["bodies_found"];
        if (found.number() > m["bodies"].number()) {
            m.set("bodies", found);
            auto ctx = Value::table(L);
            ctx.set("bodies", found);
            act(m, action, ctx);
        }
    }
    auto exit = def["exit"];
    if (exit["at"] && m["exits_shown"]) {
        if (auto ref = object(exit["at"])) {
            double radius = exit["radius"].number(150);
            if (distance(player, api["world"]["get_pos"].callN(3, ref)) <= radius * radius)
                m.method("exit_used", exit["at"]);
        }
    }
    return 0;
}
int sceneLoaded(lua_State *L)
{
    auto m = mission(L);
    // A loaded save hands back its progress next, and a save without any
    // starts the mission in the next frame.
    if (obm(L)["save"]["loading"].call())
        m.set("started", false);
    else if (m.method("active"))
        m.method("start");
    return 0;
}
int onSave(lua_State *L)
{
    lua_settop(L, 0);
    auto m = mission(L);
    if (!m["started"] || m["ended"] || !m.method("active"))
        return 0;
    return progress(m).result();
}
int onLoad(lua_State *L)
{
    lua_settop(L, 1);
    auto m = mission(L);
    if (m.method("active"))
        m.method("start", Value(L, 1));
    return 0;
}
int onFrame(lua_State *L)
{
    lua_settop(L, 1);
    auto m = mission(L);
    if (m.method("active")) {
        if (!m["started"])
            m.method("start");
        m.method("frame", Value(L, 1));
    }
    return 0;
}
int onKilled(lua_State *L)
{
    lua_settop(L, 1);
    auto m = mission(L);
    if (m["started"] && m.method("active"))
        m.method("killed", Value(L, 1));
    return 0;
}
int onExit(lua_State *L)
{
    lua_settop(L, 1);
    auto m = mission(L);
    if (m["started"] && m.method("active"))
        m.method("exit_used", Value(L, 1)["msg"]);
    return 0;
}
int outcome(lua_State *L)
{
    lua_settop(L, 2);
    auto m = mission(L);
    if (!m["started"] || m["ended"] || !m.method("active"))
        return 0;
    Value kind(L, 1), reason(L, 2);
    message(L, "log", "outcome %s %s", kind.text(), reason.text());
    m.set("ended", true);
    m.set("state", kind.is("complete") ? "complete" : "failed");
    auto ctx = Value::table(L);
    ctx.set("reason", reason);
    m.set("reason", reason);
    auto def = m["def"], results = def["results"], api = obm(L);
    act(m, def["on"][kind.is("complete") ? "complete" : "failed"], ctx);
    // The campaign has screens of its own for this, which a standalone level uses too.
    if (ModFrontUses(MOD_FRONT_RESULTS))
        ModFrontBuild(L, api.index, m.index, "results");
    else if (!results.isFalse() && api["level"]["info"].call()["world"])
        api["mission"]["results"].run(results, m);
    return 0;
}
// The game's Briefing button in a level without the game's own briefing.
int onBriefing(lua_State *L)
{
    lua_settop(L, 0);
    auto m = mission(L), api = obm(L);
    if (!m["started"] || m["ended"] || m["briefing"] || !m.method("active"))
        return 0;
    if (auto briefing = m["def"]["briefing"])
        api["mission"]["briefing"].run(briefing, Value::nil(L), m);
    else
        api["mission"]["show_objectives"].run(m);
    return 0;
}
const luaL_Reg methods[] = { { "active", active }, { "complete_objective", completeObjective }, { "complete", complete },
    { "fail", fail }, { "send_exits", sendExits }, { "show_exits", showExits }, { "start", start }, { "remaining", remaining },
    { "check_targets", checkTargets }, { "killed", killed }, { "exit_used", exitUsed }, { "frame", frame }, { nullptr, nullptr } };
int define(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    Value def(L, 1), m = Value::table(L), api = obm(L);
    m.set("def", def);
    m.set("state", "idle");
    m.set("started", false);
    m.set("targets", Value::table(L));
    m.set("exits", Value::table(L));
    lua_pushvalue(L, lua_upvalueindex(2));
    lua_setmetatable(L, m.index);
    auto on = api["on"];
    on.run("scene_loaded", closure(L, sceneLoaded, m));
    api["save"]["keep"].run("obm.mission", closure(L, onSave, m), closure(L, onLoad, m));
    on.run("frame", closure(L, onFrame, m));
    on.run("actor_killed", closure(L, onKilled, m));
    on.run("mission_ended", closure(L, outcome, m));
    on.run("briefing_menu", closure(L, onBriefing, m));
    ModFrontDefined(L, api.index, m.index);
    auto exit = def["exit"];
    if (!exit.isFalse()) {
        auto messages = exit["message"];
        if (!messages) {
            messages = Value::table(L);
            messages.set(1, "WorldExit");
            messages.set(2, "M01_ExitPlane");
        }
        list(messages).each([&](Value msg, int) { api["scripts"]["on_message"].run(msg, closure(L, onExit, m)); });
    }
    return m.result();
}
const luaL_Reg missionFunctions[] = OBM_REG_missionFunctions;
} // namespace
void ModLuaRegisterMissionLibrary(lua_State *L)
{
    Value api = Value::top(L), library = api["mission"];
    if (!library) {
        library = Value::table(L);
        api.set("mission", library);
    }
    Value meta = Value::table(L);
    meta.set("__index", meta);
    api.push();
    luaL_setfuncs(L, methods, 1);
    library.push();
    api.push();
    meta.push();
    luaL_setfuncs(L, missionFunctions, 2);
    lua_settop(L, api.index);
}
