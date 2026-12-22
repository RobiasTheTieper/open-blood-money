// Calls between environments cross the same protected boundary as events.
#include "engine/mods/_sdl/modluastate.h"

namespace {
int Publish(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    auto mod = ModLuaCallerRecord();
    lua_rawgeti(L, LUA_REGISTRYINDEX, mod->lExportsRef);
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, name);
    return 0;
}

int Call(lua_State *L)
{
    const char *owner = luaL_checkstring(L, 1);
    const char *name = luaL_checkstring(L, 2);
    int base = lua_gettop(L);
    auto mod = FindModRecord(owner);
    if (!mod || mod->bFailed || mod->lExportsRef <= 0)
        return luaL_error(L, "provider '%s' unavailable", owner);
    lua_rawgeti(L, LUA_REGISTRYINDEX, mod->lExportsRef);
    lua_getfield(L, -1, name);
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1))
        return luaL_error(L, "no export '%s' in '%s'", name, owner);
    luaL_checkstack(L, base + 8, "export arguments");
    for (int i = 3; i <= base; ++i)
        ModLuaCopyArg(L, i);
    if (!CallScoped(L, base - 2, LUA_MULTRET, owner, name, false))
        return luaL_error(L, "export '%s' from '%s' failed", name, owner);
    int results = lua_gettop(L) - base;
    luaL_checkstack(L, results + 8, "export results");
    for (int i = 1; i <= results; ++i)
        ModLuaCopyArg(L, base + i);
    return results;
}

int Names(lua_State *L)
{
    auto mod = FindModRecord(luaL_checkstring(L, 1));
    if (!mod || mod->bFailed || mod->lExportsRef <= 0)
        return 0;
    lua_rawgeti(L, LUA_REGISTRYINDEX, mod->lExportsRef);
    lua_newtable(L);
    lua_pushnil(L);
    int i = 0;
    while (lua_next(L, -3)) {
        lua_pop(L, 1);
        lua_pushvalue(L, -1);
        lua_rawseti(L, -3, ++i);
    }
    return 1;
}

const SModPackage *Package(lua_State *L)
{
    auto info = ModLuaFindActiveMod(luaL_optstring(L, 2, g_ModLua.szCurrentModId));
    return info ? info->pPackage : nullptr;
}
int Read(lua_State *L)
{
    size_t size = 0;
    void *bytes = ModPackageReadFile(Package(L), luaL_checkstring(L, 1), &size);
    if (!bytes) {
        lua_pushnil(L);
        lua_pushliteral(L, "file unavailable");
        return 2;
    }
    lua_pushlstring(L, static_cast<const char *>(bytes), size);
    SDL_free(bytes);
    return 1;
}
int Files(lua_State *L)
{
    const auto package = Package(L);
    auto dir = luaL_optstring(L, 1, "");
    lua_newtable(L);
    ModPackageFiles(package, dir, [](void *data, const char *path) {
        auto state=static_cast<lua_State *>(data);
        lua_pushstring(state,path);
        lua_rawseti(state,-2,lua_rawlen(state,-2)+1); }, L);
    return 1;
}
// Keep failed watch expressions local to the inspector. The outer protected
// call supplies the chosen mod's identity for native lookups and callbacks.
int RunWatch(lua_State *L)
{
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    return 1;
}

int Evaluate(lua_State *L)
{
    const char *owner = luaL_optstring(L, 2, nullptr);
    auto mod = owner ? FindModRecord(owner) : ModLuaCallerRecord();
    if (!mod || mod->bFailed || mod->lEnvRef < 0) {
        lua_pushnil(L);
        lua_pushliteral(L, "mod environment unavailable");
        return 2;
    }
    luaL_checktype(L, 1, LUA_TSTRING);
    auto source = lua_pushfstring(L, "return %s", lua_tostring(L, 1));
    lua_rawgeti(L, LUA_REGISTRYINDEX, mod->lEnvRef);
    if (!LoadModChunk(L, source, SDL_strlen(source), "=watch", -1)) {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    if (!owner || !SDL_strcmp(owner, g_ModLua.szCurrentModId))
        return RunWatch(L);
    const int base = lua_gettop(L) - 1;
    lua_pushcfunction(L, RunWatch);
    lua_insert(L, -2);
    if (!ProtectedCall(L, 1, LUA_MULTRET, owner, "watch")) {
        lua_pushnil(L);
        lua_pushliteral(L, "watch failed");
        return 2;
    }
    return lua_gettop(L) - base;
}

int Listeners(lua_State *L)
{
    auto id = ModLuaOwnerArg(L);
    lua_newtable(L);
    int index = 0;
    for (int i = 0; i < g_ModLua.lListenerCount; ++i) {
        auto &listener = g_ModLua.aListeners[i];
        auto &cb = listener.Callback;
        if ((id && SDL_strcmp(id, cb.szModId)) || !PushCallback(L, cb))
            continue;
        lua_Debug location;
        if (!lua_isfunction(L, -1)) {
            lua_pop(L, 1);
            continue;
        }
        lua_getinfo(L, ">S", &location);
        lua_newtable(L);
        lua_pushstring(L, cb.szModId);
        lua_setfield(L, -2, "owner");
        lua_pushstring(L, listener.szEvent);
        lua_setfield(L, -2, "event");
        lua_pushinteger(L, listener.lPriority);
        lua_setfield(L, -2, "priority");
        lua_pushfstring(L, "%s:%d", location.short_src, location.linedefined);
        lua_setfield(L, -2, "source");
        lua_rawseti(L, -2, ++index);
    }
    return 1;
}
int Profiler(lua_State *L)
{
    if (!lua_isnoneornil(L, 1))
        g_ModLua.bProfileSources = lua_toboolean(L, 1);
    lua_newtable(L);
    int index = 0;
    for (int i = 0; i < g_ModLua.lModCount; ++i) {
        auto &mod = g_ModLua.aMods[i];
        for (int j = 0; j < mod.lContextCount; ++j) {
            auto row = mod.aContexts[j];
            lua_createtable(L, 0, 6);
            lua_pushstring(L, mod.szId);
            lua_setfield(L, -2, "owner");
            lua_pushstring(L, row.szName);
            lua_setfield(L, -2, "name");
            lua_pushinteger(L, row.calls);
            lua_setfield(L, -2, "calls");
            lua_pushinteger(L, row.allocated);
            lua_setfield(L, -2, "allocated");
            lua_pushinteger(L, row.freed);
            lua_setfield(L, -2, "freed");
            lua_pushnumber(L, row.ticks * 1000.0 / SDL_GetPerformanceFrequency());
            lua_setfield(L, -2, "ms");
            lua_rawseti(L, -2, ++index);
        }
    }
    return 1;
}
int Watch(lua_State *L)
{
    if (!lua_isnoneornil(L, 1))
        g_ModLua.bWatchFiles = lua_toboolean(L, 1);
    lua_pushboolean(L, g_ModLua.bWatchFiles);
    return 1;
}
uint64 Stamp(const SModInfo &info, const char *file)
{
    if (!file[0] || info.bArchive)
        return 0;
    char path[USER_FILE_MAX_PATH];
    SDL_PathInfo stat;
    SDL_snprintf(path, sizeof(path), "%s/%s", info.szPath, file);
    return SDL_GetPathInfo(path, &stat) ? uint64(stat.modify_time) * 1099511628211ULL + stat.size : 0;
}
} // namespace

void ModLuaWatchFiles()
{
    auto &s = g_ModLua;
    if (!s.bWatchFiles || SDL_GetTicks() < s.lNextFilePoll)
        return;
    s.lNextFilePoll = SDL_GetTicks() + 500;
    ModAnimationsWatch();
    for (int i = 0; i < s.lModCount; ++i) {
        auto &mod = s.aMods[i];
        auto info = ModLuaFindActiveMod(mod.szId);
        if (!info || info->bArchive)
            continue;
        uint64 hash = Stamp(*info, info->szLuaEntry);
        if (s.LevelMission.bLoaded && !SDL_strcmp(s.LevelMission.szModId, mod.szId))
            hash += Stamp(*info, s.LevelMission.szFile);
        if (mod.lSourcesRef > 0) {
            lua_rawgeti(s.L, LUA_REGISTRYINDEX, mod.lSourcesRef);
            lua_pushnil(s.L);
            while (lua_next(s.L, -2)) {
                const char *id = lua_tostring(s.L, -1);
                for (int j = 0; j < ModManagerCount(); ++j) {
                    auto lib = ModManagerGet(j);
                    if (!SDL_strcmp(lib->szId, id)) {
                        hash += Stamp(*lib, lua_tostring(s.L, -2));
                        break;
                    }
                }
                lua_pop(s.L, 1);
            }
            lua_pop(s.L, 1);
        }
        if (mod.bSourcesPrimed && mod.lSourceHash != hash)
            mod.bReloadRequested = true;
        mod.bSourcesPrimed = true;
        mod.lSourceHash = hash;
    }
}

void ModLuaRegisterServices(lua_State *L)
{
    static const luaL_Reg published[] = OBM_REG_published;
    static const luaL_Reg imported[] = OBM_REG_imported;
    static const luaL_Reg files[] = OBM_REG_files;
    static const luaL_Reg watcher[] = OBM_REG_watcher;
    ModLuaAddNamespace(L, "exports", published);
    ModLuaAddNamespace(L, "imports", imported);
    ModLuaAddNamespace(L, "files", files);
    ModLuaAddNamespace(L, "debug", watcher);
}
