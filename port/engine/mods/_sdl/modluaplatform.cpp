// Runtime metadata, mod discovery and diagnostics for every in-game environment.
#include "engine/mods/_sdl/modluastate.h"

namespace {

void String(lua_State *L, const char *key, const char *value)
{
    lua_pushstring(L, value);
    lua_setfield(L, -2, key);
}

void Number(lua_State *L, const char *key, lua_Integer value)
{
    lua_pushinteger(L, value);
    lua_setfield(L, -2, key);
}

int Version(lua_State *L)
{
    lua_pushstring(L, OPENBLOOD_VERSION);
    return 1;
}

int Platform(lua_State *L)
{
    lua_pushstring(L, SDL_GetPlatform());
    return 1;
}

int BuildInfo(lua_State *L)
{
    lua_createtable(L, 0, 5);
    String(L, "version", OPENBLOOD_VERSION);
    String(L, "platform", SDL_GetPlatform());
    String(L, "lua", LUA_RELEASE);
    return 1;
}

int Current(lua_State *L)
{
    lua_pushstring(L, g_ModLua.szCurrentModId);
    return 1;
}

const SModInfo *Info(const char *id)
{
    for (int32 i = 0; i < ModManagerCount(); ++i) {
        const auto info = ModManagerGet(i);
        if (info && !info->bError && !SDL_strcmp(info->szId, id))
            return info;
    }
    return nullptr;
}

bool Active(const SModInfo *info)
{
    if (!info || !ModManagerIsModActive(info))
        return false;
    auto mod = FindModRecord(info->szId);
    return !mod || !mod->bFailed;
}

int List(lua_State *L)
{
    lua_newtable(L);
    int index = 0;
    for (int32 i = 0; i < ModManagerCount(); ++i) {
        auto info = ModManagerGet(i);
        if (!info || info->bError)
            continue;
        auto mod = FindModRecord(info->szId);
        lua_createtable(L, 0, 6);
        String(L, "id", info->szId);
        String(L, "name", info->szName);
        lua_pushboolean(L, Active(info));
        lua_setfield(L, -2, "active");
        lua_pushboolean(L, mod && mod->bFailed);
        lua_setfield(L, -2, "failed");
        if (mod && mod->szLastError[0])
            String(L, "last_error", mod->szLastError);
        lua_rawseti(L, -2, ++index);
    }
    return 1;
}

int IsActive(lua_State *L)
{
    lua_pushboolean(L, Active(Info(luaL_checkstring(L, 1))));
    return 1;
}

int Provide(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, ModLuaCallerRecord()->lFeaturesRef);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, name);
    return 0;
}

int HasFeature(lua_State *L)
{
    auto mod = FindModRecord(luaL_checkstring(L, 1));
    const char *name = luaL_checkstring(L, 2);
    if (mod && !mod->bFailed && mod->lFeaturesRef != LUA_NOREF) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, mod->lFeaturesRef);
        lua_getfield(L, -1, name);
        lua_pushboolean(L, lua_toboolean(L, -1));
    } else
        lua_pushboolean(L, false);
    return 1;
}

int Reload(lua_State *L)
{
    auto id = luaL_optstring(L, 1, g_ModLua.szCurrentModId);
    auto mod = FindModRecord(id);
    if (!mod) {
        bool queued = false;
        for (auto &candidate : g_ModLua.aMods) {
            auto info = ModLuaFindActiveMod(candidate.szId);
            if (info && *id && !SDL_strcmp(info->szLuaLibrary, id)) {
                candidate.bReloadRequested = true;
                queued = true;
            }
        }
        if (queued) {
            lua_pushboolean(L, true);
            return 1;
        }
    }
    if (!mod || !ModLuaFindActiveMod(id)) {
        lua_pushboolean(L, false);
        lua_pushliteral(L, "no loaded Lua environment");
        return 2;
    }
    mod->bReloadRequested = true;
    lua_pushboolean(L, true);
    return 1;
}

int Profile(lua_State *L)
{
    auto name = ModLuaResourceId(L, 1, sizeof(SLuaProfileContext::szName));
    luaL_checktype(L, 2, LUA_TFUNCTION);
    ModLuaProfileEnter(g_ModLua.lCurrentMod, name);
    int result = lua_pcall(L, lua_gettop(L) - 2, LUA_MULTRET, 0);
    ModLuaProfileLeave();
    if (result != LUA_OK)
        return lua_error(L);
    return lua_gettop(L) - 1;
}

int Resources(lua_State *L)
{
    auto id = ModLuaOwnerArg(L);
    auto &s = g_ModLua;
    auto stats = ModLuaUsage(id);
    lua_newtable(L);
    Number(L, "listeners", stats.listeners);
    Number(L, "message_hooks", stats.messages);
    Number(L, "api_hooks", stats.hooks);
    Number(L, "tasks", stats.tasks);
    Number(L, "lights", stats.lights);
    Number(L, "actions", stats.actions);
    Number(L, "ghosts", stats.ghosts);
    Number(L, "projectiles", stats.projectiles);
    Number(L, "props", stats.props);
    Number(L, "dropped_events", s.lDroppedEvents);
    auto index = ModLuaFindModIndex(id);
    Number(L, "heap_bytes", !id ? s.lHeapBytes : index < 0 ? 0
                                                           : s.alHeapByMod[index]);
    if (index >= 0) {
        const auto &mod = s.aMods[index];
        Number(L, "errors", mod.lErrors);
        if (mod.szLastError[0])
            String(L, "last_error", mod.szLastError);
        lua_pushboolean(L, mod.bFailed);
        lua_setfield(L, -2, "failed");
    }
    lua_newtable(L);
    Number(L, "listeners", MOD_LUA_MAX_LISTENERS);
    Number(L, "message_hooks", MOD_LUA_MAX_MSG_HOOKS);
    Number(L, "api_hooks", MOD_LUA_MAX_API_HOOKS);
    Number(L, "tasks", MOD_LUA_MAX_TASKS);
    Number(L, "tasks_per_mod", MOD_LUA_MAX_TASKS_PER_MOD);
    Number(L, "lights", MOD_LUA_MAX_DYN_LIGHTS);
    Number(L, "actions", MOD_LUA_MAX_ACTIONS);
    Number(L, "ghosts", MOD_LUA_MAX_GHOSTS);
    Number(L, "projectiles", MOD_LUA_MAX_PROJECTILES);
    Number(L, "props", MOD_GLB_MAX_PROPS);
    Number(L, "heap_bytes", MOD_LUA_HEAP_LIMIT);
    lua_setfield(L, -2, "limits");
    return 1;
}
} // namespace

SLuaUsage ModLuaUsage(const char *owner)
{
    auto &s = g_ModLua;
    auto matches = [owner](const char *id) { return !owner || !SDL_strcmp(owner, id); };
    auto live = [&](const SLuaCallback &cb) { return cb.lRef != LUA_NOREF && matches(cb.szModId); };
    SLuaUsage usage = {};
    for (int i = 0; i < s.lListenerCount; ++i)
        usage.listeners += live(s.aListeners[i].Callback);
    for (int i = 0; i < s.lMsgHookCount; ++i)
        usage.messages += live(s.aMsgHooks[i].Callback);
    for (int i = 0; i < s.lApiHookCount; ++i)
        usage.hooks += live(s.aApiHooks[i].Callback);
    usage.tasks = ModLuaTaskCount(owner);
    for (const auto &light : s.aDynLights)
        usage.lights += light.bActive && matches(light.szOwner);
    for (const auto &action : s.aActions)
        usage.actions += action.bActive && matches(action.szModId);
    for (const auto &ghost : s.aGhosts)
        usage.ghosts += ghost.bActive && matches(ghost.szOwner);
    for (const auto &p : s.aProjectiles)
        usage.projectiles += p.bActive && matches(p.szModId);
    for (int i = 0; i < ModPropsCount(); ++i) {
        auto prop = ModPropsGet(i);
        usage.props += prop && prop->szOwner[0] && matches(prop->szOwner);
    }
    return usage;
}

void ModLuaRegisterPlatform(lua_State *L)
{
    static const luaL_Reg s_metadata[] = OBM_REG_s_metadata;
    static const luaL_Reg mods[] = OBM_REG_mods;
    static const luaL_Reg diagnostics[] = OBM_REG_diagnostics;
    luaL_setfuncs(L, s_metadata, 0);
    ModLuaAddNamespace(L, "mods", mods);
    ModLuaAddNamespace(L, "debug", diagnostics);
}
