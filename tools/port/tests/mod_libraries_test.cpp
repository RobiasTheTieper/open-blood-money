// Run the level exporter's fixtures against the same bindings as a mod.
#include "engine/mods/_sdl/modfront.h"
#include "engine/mods/_sdl/modlualibrary.h"
extern "C" {
#include "lualib.h"
}
#include <stdio.h>

// The game's own briefing and results: `front` says which a fixture's level
// uses, and front_build is told what they are filled for.
static lua_State *s_state;
bool ModFrontUses(EModFront part) {
    lua_getglobal(s_state, "front");
    bool uses = (lua_tointeger(s_state, -1) & part) != 0;
    lua_pop(s_state, 1);
    return uses;
}
void ModFrontBuild(lua_State *L, int, int mission, const char *stage) {
    if (lua_getglobal(L, "front_build") != LUA_TFUNCTION) {
        lua_pop(L, 1);
        return;
    }
    lua_pushstring(L, stage);
    lua_pushvalue(L, mission);
    lua_call(L, 2, 0);
}
void ModFrontDefined(lua_State *, int, int) {}

static int registerLibraries(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    ModLuaRegisterMissionLibrary(L);
    const int reset = ModLuaRegisterInteractions(L);
    if (lua_gettop(L) != 1)
        return luaL_error(L, "unbalanced registration stack");
    // What the runtime calls when a scene or the mod goes.
    lua_rawgeti(L, LUA_REGISTRYINDEX, reset);
    return 1;
}
int main(int argc, char **argv) {
    auto L = luaL_newstate();
    if (!L)
        return 1;
    s_state = L;
    luaL_openlibs(L);
    lua_register(L, "register_libraries", registerLibraries);
    lua_newtable(L);
    for (int i = 1; i < argc; i++) {
        lua_pushstring(L, argv[i]);
        lua_seti(L, -2, i);
    }
    lua_setglobal(L, "arg");
    bool ok = luaL_loadfilex(L, nullptr, "t") == LUA_OK && lua_pcall(L, 0, 0, 0) == LUA_OK;
    if (!ok)
        fprintf(stderr, "%s\n", lua_tostring(L, -1));
    lua_close(L);
    return ok ? 0 : 1;
}
