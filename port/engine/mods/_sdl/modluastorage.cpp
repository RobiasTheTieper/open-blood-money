#include "engine/mods/_sdl/modluastate.h"

#include <zlib.h>

static SModJson *ReadDocument(const char *path)
{
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE || info.size > MOD_JSON_MAX_FILE_SIZE)
        return nullptr;
    size_t size = 0;
    auto bytes = static_cast<char *>(SDL_LoadFile(path, &size));
    if (!bytes)
        return nullptr;
    SModJson *value = nullptr;
    if (size > 4 && !SDL_memcmp(bytes, "OBMZ", 4)) {
        uLongf length = MOD_JSON_MAX_FILE_SIZE;
        auto raw = static_cast<Bytef *>(SDL_malloc(length));
        if (raw && uncompress(raw, &length, reinterpret_cast<Bytef *>(bytes + 4), size - 4) == Z_OK)
            value = ModJsonParse(reinterpret_cast<char *>(raw), length);
        SDL_free(raw);
    } else if (size <= MOD_JSON_MAX_FILE_SIZE)
        value = ModJsonParse(bytes, size);
    SDL_free(bytes);
    return value;
}

static const char *const suffix[] = { "", ".bak", ".bak2", ".bak3" };

// A storage key as a file name: letters, digits, '_', '-' and '.', no "..",
// not starting with '.', and short enough to fit (longer keys are refused,
// not cut, so two keys never share a file).
static bool SanitizeKey(const char *pszIn, char *pszOut, size_t lSize)
{
    if (!pszIn || !pszIn[0] || pszIn[0] == '.')
        return false;
    size_t lOut = 0;
    for (const char *p = pszIn; *p; p++) {
        unsigned char c = static_cast<unsigned char>(*p);
        if (lOut + 1 >= lSize || !(SDL_isalnum(c) || c == '_' || c == '-' || c == '.'))
            return false;
        pszOut[lOut++] = static_cast<char>(c);
    }
    pszOut[lOut] = 0;
    return SDL_strstr(pszOut, "..") == 0;
}

static bool StorageFilePath(const char *pszModId, const char *pszKey, char *pszPath, size_t lSize)
{
    char szMod[64];
    char szKey[64];
    if (pszModId && !SDL_strcmp(pszModId, MOD_LUA_CONSOLE_ID))
        SDL_strlcpy(szMod, MOD_LUA_CONSOLE_ID, sizeof(szMod));
    else if (!ModIdIsValid(pszModId) || !SanitizeKey(pszModId, szMod, sizeof(szMod)))
        return false;
    if (!SanitizeKey(pszKey, szKey, sizeof(szKey)))
        return false;
    char szRel[192];
    SDL_snprintf(szRel, sizeof(szRel), "mod_saves/%s/%s.json", szMod, szKey);
    char szFull[USER_FILE_MAX_PATH];
    UserFilePath(szRel, szFull);
    SDL_strlcpy(pszPath, szFull, lSize);
    return true;
}

static int LuaStorageRead(lua_State *L)
{
    size_t keyLength;
    const char *pszKey = luaL_checklstring(L, 1, &keyLength);
    luaL_argcheck(L, keyLength == SDL_strlen(pszKey), 1, "invalid storage key");
    const char *pszModId = lua_isstring(L, lua_upvalueindex(1)) ? lua_tostring(L, lua_upvalueindex(1)) : g_ModLua.szCurrentModId;
    char szPath[USER_FILE_MAX_PATH];
    if (!StorageFilePath(pszModId, pszKey, szPath, sizeof(szPath))) {
        lua_pushnil(L);
        lua_pushliteral(L, "invalid key");
        return 2;
    }
    bool exists = false;
    int first = 0, last = 3;
    if (!lua_isnoneornil(L, 2)) {
        auto slot = luaL_checkinteger(L, 2);
        luaL_argcheck(L, slot >= 0 && slot <= 3, 2, "backup index must be 0..3");
        first = last = int(slot);
    }
    for (int i = first; i <= last; ++i) {
        char file[USER_FILE_MAX_PATH + 8];
        SDL_snprintf(file, sizeof(file), "%s%s", szPath, suffix[i]);
        auto document = ReadDocument(file);
        if (document) {
            PushJsonToLua(L, document);
            ModJsonFree(document);
            if (!i || first == last)
                return 1;
            lua_pushliteral(L, "recovered");
            return 2;
        }
        exists |= SDL_GetPathInfo(file, nullptr);
    }
    lua_pushnil(L);
    lua_pushstring(L, exists ? "invalid" : "missing");
    return 2;
}

static int LuaStorageWrite(lua_State *L)
{
    size_t keyLength;
    const char *pszKey = luaL_checklstring(L, 1, &keyLength);
    luaL_argcheck(L, keyLength == SDL_strlen(pszKey), 1, "invalid storage key");
    const char *pszModId = lua_isstring(L, lua_upvalueindex(1)) ? lua_tostring(L, lua_upvalueindex(1)) : g_ModLua.szCurrentModId;
    char szPath[USER_FILE_MAX_PATH];
    if (!StorageFilePath(pszModId, pszKey, szPath, sizeof(szPath))) {
        lua_pushboolean(L, 0);
        return 1;
    }
    bool tooLarge = false;
    luaL_checkany(L, 2);
    ModLuaValidateData(L, 2);
    SModJson *pJson = ModLuaToJson(L, 2, &tooLarge);
    if (tooLarge) {
        ModJsonFree(pJson);
        return luaL_error(L, "storage value has more than %d values, or a table with more than %d keys",
            static_cast<int>(MOD_JSON_MAX_NODES), static_cast<int>(MOD_JSON_MAX_MEMBERS));
    }
    if (!pJson) {
        lua_pushboolean(L, 0);
        return 1;
    }
    char *pszText = ModJsonSerialize(pJson, true);
    ModJsonFree(pJson);
    // A value too big to read back is not written.
    if (!pszText || SDL_strlen(pszText) > MOD_JSON_MAX_FILE_SIZE) {
        SDL_free(pszText);
        return luaL_error(L, "storage value is larger than %d bytes as JSON", static_cast<int>(MOD_JSON_MAX_FILE_SIZE));
    }
    size_t size = SDL_strlen(pszText);
    if (lua_toboolean(L, 3)) {
        uLongf length = compressBound(size);
        auto packed = static_cast<char *>(SDL_malloc(length + 4));
        if (packed && compress2(reinterpret_cast<Bytef *>(packed + 4), &length, reinterpret_cast<Bytef *>(pszText), size, Z_BEST_SPEED) == Z_OK && length + 4 < size) {
            SDL_memcpy(packed, "OBMZ", 4);
            SDL_free(pszText);
            pszText = packed;
            size = length + 4;
        } else
            SDL_free(packed);
    }
    bool bOk = true;
    for (int i = 3; i > 0 && bOk; --i) {
        char previous[USER_FILE_MAX_PATH + 8], backup[USER_FILE_MAX_PATH + 8];
        SDL_snprintf(previous, sizeof(previous), "%s%s", szPath, suffix[i - 1]);
        SDL_snprintf(backup, sizeof(backup), "%s%s", szPath, suffix[i]);
        auto old = ReadDocument(previous);
        if (!old)
            continue;
        ModJsonFree(old);
        size_t bytes = 0;
        void *copy = SDL_LoadFile(previous, &bytes);
        bOk = copy && UserWriteFile(backup, copy, bytes);
        SDL_free(copy);
    }
    bOk = bOk && UserWriteFile(szPath, pszText, size);
    SDL_free(pszText);
    lua_pushboolean(L, bOk ? 1 : 0);
    if (!bOk) {
        lua_pushliteral(L, "write failed");
        return 2;
    }
    return 1;
}

static int LuaStorageSize(lua_State *L)
{
    size_t length;
    const char *key = luaL_checklstring(L, 1, &length);
    const char *owner = lua_tostring(L, lua_upvalueindex(1));
    char path[USER_FILE_MAX_PATH];
    SDL_PathInfo info;
    if (length != SDL_strlen(key) || !StorageFilePath(owner, key, path, sizeof(path))) {
        lua_pushnil(L);
        lua_pushliteral(L, "invalid key");
        return 2;
    }
    if (!SDL_GetPathInfo(path, &info)) {
        lua_pushnil(L);
        lua_pushliteral(L, "missing");
        return 2;
    }
    lua_pushinteger(L, info.size);
    return 1;
}

static int LuaStorageDelete(lua_State *L)
{
    size_t keyLength;
    const char *pszKey = luaL_checklstring(L, 1, &keyLength);
    luaL_argcheck(L, keyLength == SDL_strlen(pszKey), 1, "invalid storage key");
    const char *pszModId = lua_isstring(L, lua_upvalueindex(1)) ? lua_tostring(L, lua_upvalueindex(1)) : g_ModLua.szCurrentModId;
    char szPath[USER_FILE_MAX_PATH];
    bool bOk = StorageFilePath(pszModId, pszKey, szPath, sizeof(szPath));
    bool removed = false;
    if (bOk) {
        for (auto ext : suffix) {
            char file[USER_FILE_MAX_PATH + 8];
            SDL_snprintf(file, sizeof(file), "%s%s", szPath, ext);
            if (SDL_GetPathInfo(file, 0)) {
                removed = true;
                bOk &= SDL_RemovePath(file);
            }
        }
    }
    lua_pushboolean(L, removed && bOk);
    return 1;
}

static SDL_EnumerationResult AddStorageKey(void *pUser, const char *, const char *pszName)
{
    lua_State *L = static_cast<lua_State *>(pUser);
    const size_t lLength = SDL_strlen(pszName);
    char szKey[64];
    if (lLength <= 5 || lLength - 5 >= sizeof(szKey) || SDL_strcasecmp(pszName + lLength - 5, ".json") != 0)
        return SDL_ENUM_CONTINUE;
    SDL_memcpy(szKey, pszName, lLength - 5);
    szKey[lLength - 5] = 0;
    char szCheck[64];
    if (!SanitizeKey(szKey, szCheck, sizeof(szCheck)))
        return SDL_ENUM_CONTINUE;
    lua_pushstring(L, szKey);
    lua_rawseti(L, -2, static_cast<lua_Integer>(lua_rawlen(L, -2)) + 1);
    return SDL_ENUM_CONTINUE;
}

static int StorageKeyLess(const void *pA, const void *pB)
{
    return SDL_strcmp(*static_cast<const char *const *>(pA), *static_cast<const char *const *>(pB));
}

// The mod's storage keys, sorted.
static int LuaStorageKeys(lua_State *L)
{
    const char *pszModId = lua_isstring(L, lua_upvalueindex(1)) ? lua_tostring(L, lua_upvalueindex(1)) : g_ModLua.szCurrentModId;
    char szPath[USER_FILE_MAX_PATH];
    lua_newtable(L);
    if (!StorageFilePath(pszModId, "x", szPath, sizeof(szPath)))
        return 1;
    char *pszSlash = SDL_strrchr(szPath, '/');
    char *pszBack = SDL_strrchr(szPath, '\\');
    if (pszBack > pszSlash)
        pszSlash = pszBack;
    if (!pszSlash)
        return 1;
    pszSlash[1] = 0;
    SDL_EnumerateDirectory(szPath, AddStorageKey, L);
    const lua_Integer lCount = static_cast<lua_Integer>(lua_rawlen(L, -1));
    if (lCount < 2)
        return 1;
    const char **ppKeys = static_cast<const char **>(SDL_malloc(sizeof(char *) * static_cast<size_t>(lCount)));
    if (!ppKeys)
        return 1;
    for (lua_Integer i = 1; i <= lCount; i++) {
        lua_rawgeti(L, -1, i);
        ppKeys[i - 1] = lua_tostring(L, -1);
        lua_pop(L, 1);
    }
    SDL_qsort(ppKeys, static_cast<size_t>(lCount), sizeof(char *), StorageKeyLess);
    lua_createtable(L, static_cast<int>(lCount), 0);
    for (lua_Integer i = 1; i <= lCount; i++) {
        lua_pushstring(L, ppKeys[i - 1]);
        lua_rawseti(L, -2, i);
    }
    SDL_free(ppKeys);
    lua_remove(L, -2);
    return 1;
}

int LuaDevModSave(lua_State *L)
{
    const char *pszMod = luaL_checkstring(L, 1);
    luaL_argcheck(L, ModIdIsValid(pszMod), 1, "invalid mod id");
    const bool bRead = !lua_isnoneornil(L, 2);
    lua_pushvalue(L, 1);
    lua_pushcclosure(L, bRead ? LuaStorageRead : LuaStorageKeys, 1);
    if (bRead)
        lua_pushvalue(L, 2);
    const int lBase = lua_gettop(L) - 1 - bRead;
    lua_call(L, bRead, LUA_MULTRET);
    return lua_gettop(L) - lBase;
}

// --- Per-mod Config (mod.json settings) ---

static int LuaConfigGet(lua_State *L)
{
    const char *pszKey = luaL_checkstring(L, 1);
    const SModSettingDef *pDef = ModManagerFindSetting(g_ModLua.szCurrentModId, pszKey);
    if (!pDef) {
        if (lua_gettop(L) >= 2)
            lua_pushvalue(L, 2);
        else
            lua_pushnil(L);
        return 1;
    }
    if (pDef->eType == MOD_SETTING_BOOL)
        lua_pushboolean(L, pDef->bValueBool ? 1 : 0);
    else if (pDef->eType == MOD_SETTING_INT)
        lua_pushinteger(L, static_cast<lua_Integer>(pDef->dValueNum));
    else if (pDef->eType == MOD_SETTING_FLOAT)
        lua_pushnumber(L, pDef->dValueNum);
    else if (const char *pszChoice = ModManagerSettingChoiceText(pDef))
        lua_pushstring(L, pszChoice);
    else if (pDef->eType == MOD_SETTING_STRING)
        lua_pushstring(L, pDef->szValueStr);
    else
        lua_pushnil(L);
    return 1;
}

static int LuaConfigSet(lua_State *L)
{
    const char *pszKey = luaL_checkstring(L, 1);
    bool bOk = false;
    switch (lua_type(L, 2)) {
    case LUA_TBOOLEAN:
        bOk = ModManagerSetSettingByKey(g_ModLua.szCurrentModId, pszKey, lua_toboolean(L, 2) != 0, 0.0, 0, 0);
        break;
    case LUA_TNUMBER:
        bOk = ModManagerSetSettingByKey(g_ModLua.szCurrentModId, pszKey, false, lua_tonumber(L, 2), 0, 1);
        break;
    case LUA_TSTRING:
        bOk = ModManagerSetSettingByKey(g_ModLua.szCurrentModId, pszKey, false, 0.0, lua_tostring(L, 2), 2);
        break;
    default:
        break;
    }
    lua_pushboolean(L, bOk ? 1 : 0);
    return 1;
}

static const luaL_Reg s_aObmConfigFunctions[] = OBM_REG_s_aObmConfigFunctions;

// obm.storage; each mod's environment gets its own copies bound to its id.
static const luaL_Reg s_aObmStorageFunctions[] = OBM_REG_s_aObmStorageFunctions;

void ModLuaRegisterStorage(lua_State *L, bool launcher)
{
    if (!launcher)
        ModLuaAddNamespace(L, "config", s_aObmConfigFunctions);
    ModLuaAddNamespace(L, "storage", s_aObmStorageFunctions);
}

void ModLuaBindStorage(lua_State *L, const char *pszModId)
{
    lua_getfield(L, -1, "storage");
    lua_pushstring(L, pszModId);
    luaL_setfuncs(L, s_aObmStorageFunctions, 1);
    lua_pop(L, 1);
}
