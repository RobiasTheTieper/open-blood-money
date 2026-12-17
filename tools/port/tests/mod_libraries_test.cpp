// Run the level exporter's fixtures against the same bindings as a mod.
#include "engine/mods/_sdl/modlualibrary.h"
extern "C" {
#include "lualib.h"
}
#include <stdio.h>

static int registerLibraries(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    ModLuaRegisterMissionLibrary(L);
    ModLuaRegisterInteractions(L);
    if (lua_gettop(L) != 1)
        return luaL_error(L, "unbalanced registration stack");
    return 0;
}
int main(int argc, char **argv) {
    auto L = luaL_newstate();
    if (!L)
        return 1;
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
