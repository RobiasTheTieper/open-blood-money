#pragma once
#include "engine/mods/_sdl/modluastate.h"

inline void ModCheckPoint(lua_State *L, int lArg, float *vOut)
{
    vOut[0] = static_cast<float>(ModCheckFinite(L, lArg));
    vOut[1] = static_cast<float>(ModCheckFinite(L, lArg + 1));
    vOut[2] = static_cast<float>(ModCheckFinite(L, lArg + 2));
}

inline void SetNumberField(lua_State *L, const char *pszKey, lua_Number fValue)
{
    lua_pushnumber(L, fValue);
    lua_setfield(L, -2, pszKey);
}

inline void SetIntegerField(lua_State *L, const char *pszKey, lua_Integer lValue)
{
    lua_pushinteger(L, lValue);
    lua_setfield(L, -2, pszKey);
}

inline void SetBoolField(lua_State *L, const char *pszKey, bool bValue)
{
    lua_pushboolean(L, bValue ? 1 : 0);
    lua_setfield(L, -2, pszKey);
}

inline void SetStringField(lua_State *L, const char *pszKey, const char *pszValue)
{
    lua_pushstring(L, pszValue);
    lua_setfield(L, -2, pszKey);
}
