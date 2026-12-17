#include <float.h>
#include "engine/mods/_sdl/modluastate.h"

// Pushes a JSON value as Lua (the parser limits the nesting depth).
void PushJsonToLua(lua_State *L, const SModJson *pJson)
{
    luaL_checkstack(L, 3, "JSON value nested too deeply");
    if (!pJson || pJson->eType == MOD_JSON_NULL) {
        lua_pushnil(L);
        return;
    }
    switch (pJson->eType) {
    case MOD_JSON_BOOL:
        lua_pushboolean(L, pJson->bValue ? 1 : 0);
        break;
    case MOD_JSON_NUMBER: {
        // Whole numbers inside the integer range become Lua integers.
        if (pJson->fValue >= -9007199254740992.0 && pJson->fValue <= 9007199254740992.0 &&
            static_cast<double>(static_cast<lua_Integer>(pJson->fValue)) == pJson->fValue)
            lua_pushinteger(L, static_cast<lua_Integer>(pJson->fValue));
        else
            lua_pushnumber(L, pJson->fValue);
        break;
    }
    case MOD_JSON_STRING:
        lua_pushstring(L, pJson->pszValue ? pJson->pszValue : "");
        break;
    case MOD_JSON_ARRAY:
        lua_createtable(L, static_cast<int>(pJson->lCount), 0);
        for (uint32 i = 0; i < pJson->lCount; i++) {
            PushJsonToLua(L, pJson->ppItems[i]);
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
        break;
    case MOD_JSON_OBJECT:
        lua_createtable(L, 0, static_cast<int>(pJson->lCount));
        for (uint32 i = 0; i < pJson->lCount; i++) {
            PushJsonToLua(L, pJson->pMembers[i].pValue);
            lua_setfield(L, -2, pJson->pMembers[i].pszKey);
        }
        break;
    default:
        lua_pushnil(L);
        break;
    }
}

// What a conversion has used so far. A value the JSON reader would refuse
// (more values in all than MOD_JSON_MAX_NODES, an object with more than
// MOD_JSON_MAX_MEMBERS keys) is refused when written, so obm.storage.read can
// always read back what obm.storage.write stored. The count also bounds the
// work for a table that holds itself many times over, which the depth limit
// alone lets grow as (entries per table) to the 33rd power.
struct SLuaToJson {
    uint32 lValues;
    bool bTooLarge;
    bool bDescribe;
};

// Converts a Lua value to JSON; tables nested deeper than 32 levels, and
// values JSON cannot hold, become null.
static SModJson *LuaToJson(lua_State *L, int idx, int depth, SLuaToJson *pState)
{
    if (pState->bTooLarge || ++pState->lValues > MOD_JSON_MAX_NODES) {
        pState->bTooLarge = true;
        return ModJsonNewNull();
    }
    if (depth > 32 || !lua_checkstack(L, 4))
        return ModJsonNewNull();
    int lAbs = lua_absindex(L, idx);
    int lType = lua_type(L, lAbs);
    switch (lType) {
    case LUA_TNIL:
        return ModJsonNewNull();
    case LUA_TBOOLEAN:
        return ModJsonNewBool(lua_toboolean(L, lAbs) != 0);
    case LUA_TNUMBER:
        return ModJsonNewNumber(lua_tonumber(L, lAbs));
    case LUA_TSTRING:
        return ModJsonNewString(lua_tostring(L, lAbs));
    case LUA_TTABLE: {
        // Detect sequential 1..N array vs object.
        bool bArray = true;
        lua_Integer lMaxKey = 0;
        lua_Integer lCount = 0;
        lua_Integer lStringKeys = 0;
        lua_pushnil(L);
        while (lua_next(L, lAbs) != 0) {
            if (lua_isinteger(L, -2)) {
                lua_Integer k = lua_tointeger(L, -2);
                if (k >= 1) {
                    if (k > lMaxKey)
                        lMaxKey = k;
                    lCount++;
                } else {
                    bArray = false;
                }
            } else {
                bArray = false;
                if (lua_type(L, -2) == LUA_TSTRING)
                    lStringKeys++;
            }
            lua_pop(L, 1);
            if (lCount > MOD_JSON_MAX_NODES || lStringKeys > MOD_JSON_MAX_MEMBERS) {
                lua_pop(L, 1);
                pState->bTooLarge = true;
                return ModJsonNewNull();
            }
        }
        if (bArray && lCount > 0 && lMaxKey == lCount) {
            SModJson *pArr = ModJsonNewArray();
            for (lua_Integer i = 1; i <= lCount && !pState->bTooLarge; i++) {
                lua_rawgeti(L, lAbs, i);
                SModJson *pItem = LuaToJson(L, -1, depth + 1, pState);
                if (!ModJsonArrayPush(pArr, pItem))
                    ModJsonFree(pItem);
                lua_pop(L, 1);
            }
            return pArr;
        }
        SModJson *pObj = ModJsonNewObject();
        lua_pushnil(L);
        while (lua_next(L, lAbs) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING && !pState->bTooLarge) {
                const char *pszKey = lua_tostring(L, -2);
                SModJson *pValue = LuaToJson(L, -1, depth + 1, pState);
                if (!ModJsonObjectSet(pObj, pszKey, pValue))
                    ModJsonFree(pValue);
            }
            lua_pop(L, 1);
        }
        return pObj;
    }
    default:
        if (!pState->bDescribe)
            return ModJsonNewNull();
        SModJson *pText = ModJsonNewString(luaL_tolstring(L, lAbs, 0));
        lua_pop(L, 1);
        return pText;
    }
}

SModJson *ModLuaDescribeJson(lua_State *L, int lIndex)
{
    SLuaToJson Convert = { 0, false, true };
    return LuaToJson(L, lIndex, 0, &Convert);
}

SModJson *ModLuaToJson(lua_State *L, int lIndex, bool *pbTooLarge)
{
    SLuaToJson Convert = { 0, false, false };
    SModJson *pJson = LuaToJson(L, lIndex, 0, &Convert);
    *pbTooLarge = Convert.bTooLarge;
    return pJson;
}

// --- Lua API functions ---

// Persistence is strict. Validate before allocating any native JSON nodes so
// a bad value cannot leave a partial save or leak a tree on lua_error.
static void CheckData(lua_State *L, int index, int depth, uint32 &count)
{
    if (++count > MOD_JSON_MAX_NODES || depth > 32)
        luaL_error(L, "too many values, cyclic data or nesting beyond 32 levels");
    int type = lua_type(L, index);
    if (type == LUA_TBOOLEAN)
        return;
    if (type == LUA_TNUMBER) {
        double n = lua_tonumber(L, index);
        if (!(n >= -DBL_MAX && n <= DBL_MAX) || (lua_isinteger(L, index) && (lua_tointeger(L, index) > 9007199254740991LL || lua_tointeger(L, index) < -9007199254740991LL)))
            luaL_error(L, "number cannot round-trip through JSON");
        return;
    }
    if (type == LUA_TSTRING) {
        if (lua_rawlen(L, index) != SDL_strlen(lua_tostring(L, index)))
            luaL_error(L, "embedded NUL in JSON string");
        return;
    }
    if (type != LUA_TTABLE)
        luaL_error(L, "cannot persist %s", luaL_typename(L, index));
    luaL_checkstack(L, 4, "storage");
    index = lua_absindex(L, index);
    lua_Integer total = 0, maxKey = 0;
    bool object = false;
    lua_pushnil(L);
    while (lua_next(L, index)) {
        ++total;
        if (lua_type(L, -2) == LUA_TSTRING) {
            if (lua_rawlen(L, -2) != SDL_strlen(lua_tostring(L, -2)))
                luaL_error(L, "embedded NUL in JSON key");
            object = true;
        } else if (lua_isinteger(L, -2) && lua_tointeger(L, -2) > 0)
            maxKey = SDL_max(maxKey, lua_tointeger(L, -2));
        else
            luaL_error(L, "expected string keys or a dense array");
        CheckData(L, -1, depth + 1, count);
        lua_pop(L, 1);
    }
    if (maxKey && (object || total != maxKey))
        luaL_error(L, "cannot persist a sparse array or mixed table");
}
void ModLuaValidateData(lua_State *L, int index)
{
    uint32 count = 0;
    CheckData(L, index, 0, count);
}
