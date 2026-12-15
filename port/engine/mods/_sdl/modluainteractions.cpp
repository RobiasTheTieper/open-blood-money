#include "engine/mods/_sdl/modlualibrary.h"
#include <math.h>

namespace {
using namespace ModLibrary;
const char *const phases[] = {"enter", "idle", "exit"};
Value scheduler(lua_State *L)
{
    return {L, lua_upvalueindex(2)};
}
double parameter(Value value, double fallback, double min, double max)
{
    if (value.type() == LUA_TNIL)
        return fallback;
    double n = lua_tonumber(value.L, value.index);
    if (value.type() != LUA_TNUMBER || !(n >= min && n <= max))
        luaL_error(value.L, "invalid interaction parameter");
    return n;
}
int rejected(lua_State *L, const char *reason)
{
    lua_pushnil(L);
    lua_pushstring(L, reason);
    return 2;
}
void release(Value job)
{
    if (auto clip = job["clip"]) {
        obm(job.L)["ai"]["release"].run(job["actor"], clip);
        job.set("clip", Value::nil(job.L));
    }
}
void removeJob(Value queue, Value job)
{
    int top = lua_gettop(job.L);
    for (int i = 1, n = queue.length(); i <= n; i++) {
        bool found = queue.item(i).same(job);
        lua_settop(job.L, top);
        if (!found)
            continue;
        for (int j = i; j < n; j++) {
            queue.set(j, queue.item(j + 1));
            lua_settop(job.L, top);
        }
        queue.set(n, Value::nil(job.L));
        return;
    }
}
void finish(Value job, const char *reason = nullptr)
{
    auto L = job.L;
    release(job);
    Value o = job["object"], ticket = job["ticket"];
    if (job["reserved"])
        o.set("users", int(o["users"].number()) - 1);
    else
        removeJob(o["queue"], job);
    scheduler(L)["jobs"].set(job["actor"], Value::nil(L));
    ticket.set("phase", reason ? "cancelled" : "done");
    ticket.set("done", true);
    ticket.set("reason", reason);
}
void cancel(Value job, const char *reason)
{
    if (job["walking"]) {
        auto ai = obm(job.L)["ai"], actor = job["actor"], s = ai["state"].call(actor);
        // Only stop a route that still belongs to this interaction.
        if (s && s["moving"] && s["dest_x"]) {
            double dx = s["dest_x"].number() - job["walkX"].number(), dz = s["dest_z"].number() - job["walkZ"].number();
            if (dx * dx + dz * dz < 900)
                ai["stop"].run(actor);
        }
    }
    finish(job, reason);
}
bool walk(Value job, double x, double y, double z, Value run)
{
    job.set("walkX", x);
    job.set("walkZ", z);
    Value walking = obm(job.L)["ai"]["go_to"].call(job["actor"], x, y, z, run);
    job.set("walking", walking);
    return bool(walking);
}
void advance(Value job)
{
    auto L = job.L;
    Value o = job["object"], ticket = job["ticket"];
    release(job);
    for (int i = int(job["index"].number()); i < 3; i++) {
        job.set("index", i + 1);
        const char *phase = phases[i];
        Value clip = o[phase];
        if (clip) {
            Value info = job["clips"][phase], opts = Value::table(L);
            opts.set("upper_body", info["upper_body"]);
            opts.set("lock", true);
            opts.set("anchor", true);
            opts.set("loop", i == 1);
            Value ok = obm(L)["ai"]["play_anim"].callN(2, job["actor"], clip, opts);
            if (!ok) {
                Value err(L, ok.index + 1);
                const char *msg = err.text();
                lua_pushfstring(L, "%s: %s", ticket["id"].text(), msg);
                auto warning = Value::top(L);
                obm(L)["warn"].run(warning);
                return finish(job, err ? msg : "animation failed");
            }
            job.set("clip", clip);
            job.set("remaining", info["duration"]);
        }
        if (i == 1)
            job.set("remaining", job["duration"]);
        ticket.set("phase", phase);
        if (clip || i == 1)
            return;
    }
    // Vacate an exclusive approach before the next visitor takes it.
    if (o["exclusive"] && o["queue"].length()) {
        double yaw = o["yaw"].number() * .017453292519943295;
        lua_pushboolean(L, 0);
        auto run = Value::top(L);
        if (walk(job, job["backX"].number(job["x"].number() - 130 * sin(yaw)), job["backY"].number(job["y"].number()),
                job["backZ"].number(job["z"].number() - 130 * cos(yaw)), run)) {
            ticket.set("phase", "leaving");
            job.set("leaving", 5);
            return;
        }
    }
    finish(job);
}
void update(Value job, double dt)
{
    auto L = job.L;
    Value api = obm(L), ai = api["ai"], world = api["world"], actor = job["actor"], o = job["object"],
          s = ai["state"].call(actor);
    if (!s || !s["state"].is("awake"))
        return finish(job, "unavailable");
    if (job["interrupt"] &&
        (s["routine_ready"].isFalse() || s["scared"] || s["searching"] || s["awareness"].number() >= 30))
        return cancel(job, "interrupted");
    auto tick = [&](const char *key) {
        double t = job[key].number() - dt;
        job.set(key, t);
        return t <= 0;
    };
    if (job["leaving"]) {
        if (tick("leaving") || !s["moving"])
            finish(job);
        return;
    }
    if (job["index"].number() > 0) {
        if (tick("remaining"))
            advance(job);
        return;
    }
    if (tick("timeout"))
        return cancel(job, "timeout");
    if (!job["reserved"]) {
        auto queue = o["queue"];
        int users = int(o["users"].number());
        if (!queue.item(1).same(job) || (o["exclusive"] && users))
            return;
        removeJob(queue, job);
        o.set("users", users + 1);
        job.set("reserved", true);
        job["ticket"].set("phase", "approach");
    }
    Value pos = world["get_pos"].callN(3, actor);
    if (!pos)
        return finish(job, "unavailable");
    double x = pos.number(), y = Value(L, pos.index + 1).number(), z = Value(L, pos.index + 2).number();
    double tx = job["x"].number(), ty = job["y"].number(), tz = job["z"].number(), radius = o["radius"].number();
    double d = (x - tx) * (x - tx) + (z - tz) * (z - tz);
    if (d >= 130 * 130 && d <= 180 * 180) {
        job.set("backX", x);
        job.set("backY", y);
        job.set("backZ", z);
    }
    if (fabs(y - ty) <= 35 && d <= radius * radius) {
        if (s["moving"])
            return ai["stop"].run(actor);
        job.set("walking", false);
        if (o["align"])
            world["set_pos"].run(actor, tx, ty, tz);
        world["set_yaw"].run(actor, o["yaw"]);
        advance(job);
    } else if (!s["moving"] && tick("retry")) {
        walk(job, tx, ty, tz, job["run"]);
        job.set("retry", 1);
    }
}
template <class F> void eachJob(Value jobs, F fn)
{
    auto L = jobs.L;
    int top = lua_gettop(L);
    lua_pushnil(L);
    while (lua_next(L, jobs.index)) {
        fn(Value::top(L));
        lua_settop(L, top + 1);
    }
}
int frame(lua_State *L)
{
    double dt = luaL_checknumber(L, 1);
    auto jobs = scheduler(L)["jobs"];
    if (dt <= 0)
        return 0;
    lua_pushnil(L);
    if (!lua_next(L, jobs.index))
        return 0;
    lua_pop(L, 2);
    if (!obm(L)["scene"]["menu_open"].call())
        eachJob(jobs, [&](Value job) { update(job, dt); });
    return 0;
}
void listen(Value state, const char *action)
{
    auto f = obm(state.L)[action];
    f.run("frame", state["frame"]);
    f.run("scene_unload", state["reset"]);
    f.run("shutdown", state["reset"]);
}
int reset(lua_State *L)
{
    auto state = scheduler(L);
    eachJob(state["jobs"], [](Value job) { cancel(job, "reset"); });
    state.set("objects", Value::table(L));
    listen(state, "off");
    state.set("listening", false);
    return 0;
}
int define(lua_State *L)
{
    lua_settop(L, 2);
    Value id(L, 1), spec(L, 2), state = scheduler(L);
    if (id.type() != LUA_TSTRING || id.is("") || spec.type() != LUA_TTABLE)
        return luaL_error(L, "expected an interaction ID and table");
    auto objects = state["objects"], old = objects.get(id);
    if (old && (old["users"].number() || old["queue"].length()))
        return luaL_error(L, "interaction in use: %s", id.text());
    auto o = Value::table(L), a = spec["approach"];
    if (a.type() == LUA_TTABLE) {
        Value pos = Value::table(L);
        const char *coords[] = {"x", "y", "z"};
        for (auto k : coords) {
            auto v = a[k];
            if (v.type() == LUA_TNIL)
                return luaL_error(L, "missing approach coordinate %s", k);
            pos.set(k, parameter(v, 0, -1e8, 1e8));
        }
        o.set("approach", pos);
    } else if (a.type() == LUA_TSTRING && !a.is(""))
        o.set("approach", a);
    else
        return luaL_error(L, "expected approach coordinates or a marker name");
    o.set("yaw", parameter(spec["yaw"], 0, -3600, 3600));
    o.set("radius", parameter(spec["radius"], 20, 1, 150));
    o.set("duration", parameter(spec["duration"], 5, 0, 86400));
    const char *flags[] = {"exclusive", "enabled", "align"};
    for (auto k : flags)
        o.set(k, !spec[k].isFalse());
    o.set("users", 0);
    o.set("queue", Value::table(L));
    for (auto phase : phases) {
        auto name = spec[phase];
        if (!name || name.is(""))
            continue;
        if (name.type() != LUA_TSTRING)
            return luaL_error(L, "expected animation name for %s", phase);
        o.set(phase, name);
    }
    if (!state["listening"]) {
        listen(state, "on");
        state.set("listening", true);
    }
    objects.set(id, o);
    return 0;
}
int use(lua_State *L)
{
    lua_settop(L, 3);
    Value actor(L, 1), id(L, 2), opts(L, 3), state = scheduler(L), o = state["objects"].get(id), jobs = state["jobs"];
    if (!o)
        return rejected(L, "unknown interaction");
    if (!o["enabled"])
        return rejected(L, "disabled");
    if (jobs.get(actor))
        return rejected(L, "actor busy");
    auto ai = obm(L)["ai"], world = obm(L)["world"], s = ai["state"].call(actor);
    if (!s || !s["state"].is("awake"))
        return rejected(L, "unavailable");
    if (s["locked"])
        return rejected(L, "actor busy");
    auto queue = o["queue"];
    if (opts["wait"].isFalse() && o["exclusive"] && (o["users"].number() > 0 || queue.length()))
        return rejected(L, "occupied");
    Value job = Value::table(L), a = o["approach"];
    if (a.type() == LUA_TSTRING) {
        auto ref = world["ref"].call(a);
        if (!ref)
            return rejected(L, "missing approach marker");
        auto p = world["get_pos"].callN(3, ref);
        if (!p)
            return rejected(L, "missing approach marker");
        job.set("x", p);
        job.set("y", Value(L, p.index + 1));
        job.set("z", Value(L, p.index + 2));
    } else {
        job.set("x", a["x"]);
        job.set("y", a["y"]);
        job.set("z", a["z"]);
    }
    auto clips = Value::table(L);
    for (auto phase : phases)
        if (auto name = o[phase]) {
            auto info = ai["anim_info"].call(actor, name);
            if (!info) {
                lua_pushnil(L);
                lua_pushfstring(L, "missing animation %s", lua_tostring(L, name.index));
                return 2;
            }
            clips.set(phase, info);
        }
    auto ticket = Value::table(L);
    ticket.set("id", id);
    ticket.set("phase", "queued");
    ticket.set("done", false);
    job.set("ticket", ticket);
    job.set("actor", actor);
    job.set("object", o);
    job.set("clips", clips);
    job.set("retry", 0);
    job.set("index", 0);
    job.set("duration", parameter(opts["duration"], o["duration"].number(), 0, 86400));
    job.set("timeout", parameter(opts["timeout"], 45, .1, 86400));
    job.set("run", opts["run"]);
    job.set("interrupt", !opts["interrupt"].isFalse());
    jobs.set(actor, job);
    queue.set(queue.length() + 1, job);
    return ticket.result();
}
int current(lua_State *L)
{
    lua_settop(L, 1);
    return scheduler(L)["jobs"].get(Value(L, 1))["ticket"].result();
}
int cancelActor(lua_State *L)
{
    lua_settop(L, 1);
    auto job = scheduler(L)["jobs"].get(Value(L, 1));
    if (job)
        cancel(job, "cancelled");
    return boolean(L, bool(job));
}
int status(lua_State *L)
{
    lua_settop(L, 1);
    auto o = scheduler(L)["objects"].get(Value(L, 1));
    if (!o)
        return o.result();
    auto result = Value::table(L);
    int waiting = o["queue"].length();
    result.set("enabled", o["enabled"]);
    result.set("users", o["users"]);
    result.set("waiting", waiting);
    result.set("exclusive", o["exclusive"]);
    result.set("available", o["enabled"] && (!o["exclusive"] || (!o["users"].number() && !waiting)));
    return result.result();
}
int setEnabled(lua_State *L)
{
    lua_settop(L, 2);
    auto state = scheduler(L), o = state["objects"].get(Value(L, 1));
    if (!o)
        return boolean(L, false);
    bool enabled = lua_toboolean(L, 2);
    o.set("enabled", enabled);
    if (!enabled)
        eachJob(state["jobs"], [&](Value job) {
            if (job["object"].same(o))
                cancel(job, "disabled");
        });
    return boolean(L, true);
}
const luaL_Reg interactionFunctions[] = {{"define", define}, {"use", use}, {"current", current},
    {"cancel", cancelActor}, {"status", status}, {"set_enabled", setEnabled}, {nullptr, nullptr}};
} // namespace
void ModLuaRegisterInteractions(lua_State *L)
{
    // Closures share one private scheduler per mod. Storing ticket and actor
    // references in Lua keeps them under the owning mod's heap limit.
    Value api = Value::top(L), state = Value::table(L);
    state.set("jobs", Value::table(L));
    state.set("objects", Value::table(L));
    auto bind = [&](lua_CFunction fn) {
        api.push();
        state.push();
        lua_pushcclosure(L, fn, 2);
        return Value::top(L);
    };
    state.set("frame", bind(frame));
    state.set("reset", bind(reset));
    Value interactions = Value::table(L);
    api.push();
    state.push();
    luaL_setfuncs(L, interactionFunctions, 2);
    api.set("interactions", interactions);
    lua_settop(L, api.index);
}
