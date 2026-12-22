#include "engine/debug/_sdl/debugserversdl.h"
#include "engine/mods/_sdl/modlualibrary.h"
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "engine/mods/_sdl/modluainstinct.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/mods/_sdl/modfront.h"
#include "modlua_standard.h"

// Compare layers without crossing into another mod's environment. Keep the
// layer itself on the Lua stack so the registry never pins a retired mod.
static const char *stagingOwner;
static int ResourceWinner(lua_State *L)
{
    lua_pushnil(L);
    lua_pushnil(L);
    lua_Number priority = 0;
    lua_Integer order = 0;
    while (lua_next(L, 1)) {
        lua_getfield(L, -1, "priority");
        lua_getfield(L, -2, "order");
        const auto candidate = lua_tonumber(L, -2);
        const auto serial = lua_tointeger(L, -1);
        lua_pop(L, 2);
        if (lua_isnil(L, 2) || candidate > priority || (candidate == priority && serial > order)) {
            priority = candidate;
            order = serial;
            lua_copy(L, -1, 2);
        }
        lua_pop(L, 1);
    }
    return 1;
}

static int CallbackArity(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_settop(L, 1);
    lua_Debug frame;
    if (!lua_getinfo(L, ">u", &frame))
        return 0;
    lua_pushinteger(L, frame.nparams);
    return 1;
}

static int ResourceOrigin(lua_State *L)
{
    lua_Debug frame;
    for (int i = 1; lua_getstack(L, i, &frame); ++i) {
        if (lua_getinfo(L, "Sl", &frame) && frame.currentline > 0 && SDL_strcmp(frame.source, "@obm/standard.lua")) {
            lua_pushfstring(L, "%s:%d", frame.short_src, frame.currentline);
            return 1;
        }
    }
    return 0;
}

static int LogMessage(lua_State *L, SDL_LogPriority priority)
{
    const char *msg = luaL_checkstring(L, 1);
    const char *owner = g_ModLua.szCurrentModId[0] ? g_ModLua.szCurrentModId : "lua";
    SDL_LogMessage(SDL_LOG_CATEGORY_APPLICATION, priority, "[mod:%s] %s", owner, msg);
    ConsoleAddLog("[%s] %s", owner, msg);
    return 0;
}

static int LuaObmLog(lua_State *L) { return LogMessage(L, SDL_LOG_PRIORITY_INFO); }
static int LuaObmWarn(lua_State *L) { return LogMessage(L, SDL_LOG_PRIORITY_WARN); }
static int LuaObmError(lua_State *L) { return LogMessage(L, SDL_LOG_PRIORITY_ERROR); }
static int LuaObmDebug(lua_State *L) { return LogMessage(L, SDL_LOG_PRIORITY_DEBUG); }

static int LuaHotReload(lua_State *)
{
    g_ModLua.bPendingHotReload = true;
    return 0;
}

static const luaL_Reg s_aObmFunctions[] = OBM_REG_s_aObmFunctions;

// Adds the functions to the namespace table obm[pszName] (creating it) of the
// obm table on top of the stack.
void ModLuaAddNamespace(lua_State *L, const char *pszName, const luaL_Reg *pFunctions)
{
    if (lua_getfield(L, -1, pszName) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, pszName);
    }
    luaL_setfuncs(L, pFunctions, 0);
    lua_pop(L, 1);
}

// Builds the obm table and makes it the global "obm" of the template.
static void RegisterObmGlobals(lua_State *L)
{
    lua_newtable(L);
    luaL_setfuncs(L, s_aObmFunctions, 0);
    ModLuaRegisterStorage(L, false);
    ModLuaRegisterDev(L);
    ModLuaRegisterView(L);
    ModLuaRegisterPlatform(L);
    ModLuaRegisterServices(L);
    ModLuaRegisterWidgets(L);
    ModLuaRegisterUi(L);
    ModLuaRegisterDoors(L);
    ModLuaRegisterEvents(L);
    ModLuaRegisterWorld(L);
    ModLuaRegisterPresentation(L);
    ModLuaRegisterGameplay(L);
    ModLuaRegisterScripts(L);
    ModLuaRegisterGame(L);
    ModLuaRegisterEquipment(L);
    ModLuaRegisterInstinct(L);
    ModLuaRegisterTask(L);
    ModLuaRegisterText(L);
    ModLuaRegisterSave(L);
    ModLuaRegisterMenu(L);
    ModLuaRegisterObject(L);
    ModLuaRegisterDynamics(L);
    ModLuaRegisterDebugger(L);
    ModLuaRegisterVisual(L);
    ModLuaRegisterNav(L);
    ModLuaRegisterControl(L);
    lua_setglobal(L, "obm");
}

ModContext *FindModRecord(const char *pszModId)
{
    const int32 lMod = ModLuaFindModIndex(pszModId);
    return lMod >= 0 ? &g_ModLua.aMods[lMod] : 0;
}

const SModInfo *ModLuaFindActiveMod(const char *pszModId)
{
    const int32 lCount = ModManagerCount();
    for (int32 i = 0; i < lCount; i++) {
        const SModInfo *pMod = ModManagerGet(i);
        if (pMod && SDL_strcmp(pMod->szId, pszModId) == 0 && ModManagerIsModActive(pMod))
            return pMod;
    }
    return 0;
}

// Loads a chunk of Lua source (never bytecode) and gives it the environment
// at lEnvIndex. Pushes the function, or an error message and returns false.
bool LoadModChunk(lua_State *L, const char *pBuffer, size_t lSize, const char *pszChunkName, int lEnvIndex)
{
    lEnvIndex = lua_absindex(L, lEnvIndex);
    if (luaL_loadbufferx(L, pBuffer, lSize, pszChunkName, "t") != LUA_OK)
        return false;
    lua_pushvalue(L, lEnvIndex);
    if (!lua_setupvalue(L, -2, 1))
        lua_pop(L, 1);
    return true;
}

static const SModInfo *s_pLauncherMod;

// require(name) for the mod named by upvalue 1: loads "scripts/<name>.lua",
// then "<name>.lua", with dots in the name as folders, from the mod's own
// package. The result is cached per mod.
static int LuaSandboxedRequire(lua_State *L)
{
    static char loading;
    const char *pszModName = luaL_checkstring(L, 1);
    const char *pszModId = lua_tostring(L, lua_upvalueindex(1));
    ModContext *pRecord = pszModId ? FindModRecord(pszModId) : 0;
    const SModInfo *pMod = s_pLauncherMod ? s_pLauncherMod : (pszModId ? ModLuaFindActiveMod(pszModId) : 0);
    if (!pRecord || !pMod || !pMod->pPackage)
        return luaL_error(L, "require is only available to an active mod");
    lua_rawgeti(L, LUA_REGISTRYINDEX, pRecord->lModulesRef);
    lua_getfield(L, -1, pszModName);
    if (lua_touserdata(L, -1) == &loading)
        return luaL_error(L, "circular require of '%s' in '%s'", pszModName, pszModId);
    if (!lua_isnil(L, -1))
        return 1;
    lua_pop(L, 1);
    char szModule[192];
    size_t lOut = 0;
    for (const char *p = pszModName; *p; p++) {
        if (lOut + 1 >= sizeof(szModule))
            return luaL_error(L, "module name '%s' is too long", pszModName);
        szModule[lOut++] = *p == '.' ? '/' : *p;
    }
    szModule[lOut] = 0;
    if (!lOut || SDL_strstr(szModule, "//") || szModule[0] == '/' || szModule[lOut - 1] == '/')
        return luaL_error(L, "invalid module name '%s'", pszModName);
    char szRel[256];
    SDL_snprintf(szRel, sizeof(szRel), "scripts/%s.lua", szModule);
    if (!ModPackageHasFile(pMod->pPackage, szRel)) {
        SDL_snprintf(szRel, sizeof(szRel), "%s.lua", szModule);
        if (pMod->szLuaLibrary[0] && !ModPackageHasFile(pMod->pPackage, szRel)) {
            for (int32 i = 0; i < ModManagerCount(); i++) {
                const SModInfo *pLibrary = ModManagerGet(i);
                if (pLibrary && pLibrary->pPackage && SDL_strcmp(pLibrary->szId, pMod->szLuaLibrary) == 0) {
                    pMod = pLibrary;
                    SDL_snprintf(szRel, sizeof(szRel), "scripts/%s.lua", szModule);
                    break;
                }
            }
        }
    }
    size_t lSize = 0;
    void *pData = ModPackageReadFile(pMod->pPackage, szRel, &lSize);
    if (!pData)
        return luaL_error(L, "module '%s' not found in mod '%s'", pszModName, pMod->szId);
    char szChunk[256];
    SDL_snprintf(szChunk, sizeof(szChunk), "@%s/%s", pMod->szId, szRel);
    lua_rawgeti(L, LUA_REGISTRYINDEX, pRecord->lEnvRef);
    lua_rawgeti(L, LUA_REGISTRYINDEX, pRecord->lSourcesRef);
    lua_pushstring(L, pMod->szId);
    lua_setfield(L, -2, szRel);
    pRecord->bSourcesPrimed = false;
    lua_pop(L, 1);
    const bool bLoaded = LoadModChunk(L, static_cast<const char *>(pData), lSize, szChunk, -1);
    SDL_free(pData);
    if (!bLoaded)
        return lua_error(L);
    lua_remove(L, -2);
    lua_pushlightuserdata(L, &loading);
    lua_setfield(L, -3, pszModName);
    lua_pushstring(L, pszModName);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
        lua_pushnil(L);
        lua_setfield(L, -3, pszModName);
        return lua_error(L);
    }
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, pszModName);
    return 1;
}

// load(chunk [, chunkname [, mode [, env]]]) that refuses bytecode. Without
// env the chunk runs in the calling mod's environment (upvalue 1).
static int LuaSafeLoad(lua_State *L)
{
    size_t lSize = 0;
    const char *pszChunk = lua_tolstring(L, 1, &lSize);
    const char *pszMode = luaL_optstring(L, 3, "bt");
    const bool bHasEnv = !lua_isnone(L, 4);
    if (!SDL_strchr(pszMode, 't')) {
        luaL_pushfail(L);
        lua_pushliteral(L, "attempt to load a binary chunk (mods may load Lua source only)");
        return 2;
    }
    if (!pszChunk) {
        // A reader function: concatenate the pieces it returns.
        luaL_checktype(L, 1, LUA_TFUNCTION);
        luaL_Buffer Buffer;
        luaL_buffinit(L, &Buffer);
        for (;;) {
            lua_pushvalue(L, 1);
            lua_call(L, 0, 1);
            if (lua_isnil(L, -1) || (lua_isstring(L, -1) && lua_rawlen(L, -1) == 0)) {
                lua_pop(L, 1);
                break;
            }
            if (!lua_isstring(L, -1))
                return luaL_error(L, "reader function must return a string");
            luaL_addvalue(&Buffer);
        }
        luaL_pushresult(&Buffer);
        pszChunk = lua_tolstring(L, -1, &lSize);
    }
    const char *pszName = luaL_optstring(L, 2, "=(load)");
    if (luaL_loadbufferx(L, pszChunk, lSize, pszName, "t") != LUA_OK) {
        luaL_pushfail(L);
        lua_insert(L, -2);
        return 2;
    }
    lua_pushvalue(L, bHasEnv ? 4 : lua_upvalueindex(1));
    if (!lua_setupvalue(L, -2, 1))
        lua_pop(L, 1);
    return 1;
}

// print(...) writes to the log and the F12 console, tagged with the mod.
static int LuaModPrint(lua_State *L)
{
    const int nArgs = lua_gettop(L);
    luaL_Buffer Buffer;
    luaL_buffinit(L, &Buffer);
    for (int i = 1; i <= nArgs; i++) {
        if (i > 1)
            luaL_addchar(&Buffer, '\t');
        luaL_tolstring(L, i, 0);
        luaL_addvalue(&Buffer);
    }
    luaL_pushresult(&Buffer);
    const char *pszLine = lua_tostring(L, -1);
    const char *pszModId = lua_tostring(L, lua_upvalueindex(1));
    SDL_Log("[mod:%s] %s", pszModId ? pszModId : "lua", pszLine);
    ConsoleAddLog("[%s] %s", pszModId ? pszModId : "lua", pszLine);
    return 0;
}

// collectgarbage limited to the options that do not change how the shared
// collector runs for every mod.
static int LuaSafeCollectGarbage(lua_State *L)
{
    const char *pszOption = luaL_optstring(L, 1, "collect");
    if (SDL_strcmp(pszOption, "count") == 0) {
        lua_pushnumber(L, static_cast<lua_Number>(lua_gc(L, LUA_GCCOUNT)) + lua_gc(L, LUA_GCCOUNTB) / 1024.0);
        return 1;
    }
    if (SDL_strcmp(pszOption, "collect") == 0) {
        lua_gc(L, LUA_GCCOLLECT);
        lua_pushinteger(L, 0);
        return 1;
    }
    if (SDL_strcmp(pszOption, "step") == 0) {
        const lua_Integer lStep = luaL_optinteger(L, 2, 0);
        lua_pushboolean(L, lua_gc(L, LUA_GCSTEP, static_cast<size_t>(lStep > 0 ? lStep : 0)));
        return 1;
    }
    if (SDL_strcmp(pszOption, "isrunning") == 0) {
        lua_pushboolean(L, lua_gc(L, LUA_GCISRUNNING));
        return 1;
    }
    return luaL_error(L, "collectgarbage option '%s' is not available to mods", pszOption);
}

static int LuaSafeSetMetatable(lua_State *L)
{
    const int lType = lua_type(L, 2);
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_argexpected(L, lType == LUA_TNIL || lType == LUA_TTABLE, 2, "nil or table");
    if (luaL_getmetafield(L, 1, "__metatable") != LUA_TNIL)
        return luaL_error(L, "cannot change a protected metatable");
    if (lType == LUA_TTABLE) {
        lua_pushliteral(L, "__gc");
        const int lGcType = lua_rawget(L, 2);
        lua_pop(L, 1);
        if (lGcType != LUA_TNIL)
            return luaL_error(L, "__gc metamethod is not available to mods");
    }
    lua_settop(L, 2);
    lua_setmetatable(L, 1);
    return 1;
}

// --- Environments ---
//
// The global table built at start-up is a template that no mod code sees.
// Each mod gets its own environment holding copies of it: the library tables
// and the obm namespaces are copied, so a mod that changes string.format or
// obm.storage.read changes only its own copy.

// Pushes a copy of the table at lIndex. Tables inside it are copied down to
// lDepth more levels; metatables are shared.
static void CopyTable(lua_State *L, int lIndex, int lDepth)
{
    luaL_checkstack(L, 6, "copying the mod environment");
    lIndex = lua_absindex(L, lIndex);
    lua_newtable(L);
    lua_pushnil(L);
    while (lua_next(L, lIndex) != 0) {
        if (lDepth > 0 && lua_type(L, -1) == LUA_TTABLE && !lua_rawequal(L, -1, lIndex)) {
            CopyTable(L, -1, lDepth - 1);
            lua_remove(L, -2);
        }
        lua_pushvalue(L, -2);
        lua_insert(L, -2);
        lua_rawset(L, -4);
    }
    if (lua_getmetatable(L, lIndex))
        lua_setmetatable(L, -2);
}

static int s_lTemplateRef = LUA_NOREF;

// Creates the record and the environment of a mod (or of the console).
static ModContext *CreateModEnvironment(lua_State *L, const char *pszModId)
{
    ModContext *pRecord = FindModRecord(pszModId);
    if (pRecord && (pRecord->bFailed || pRecord->lEnvRef != LUA_NOREF))
        return pRecord->bFailed ? 0 : pRecord;
    if (!pRecord) {
        if (g_ModLua.lModCount >= MOD_LUA_MAX_MODS)
            return 0;
        pRecord = &g_ModLua.aMods[g_ModLua.lModCount++];
    }
    SDL_zerop(pRecord);
    SDL_strlcpy(pRecord->szId, pszModId, sizeof(pRecord->szId));
    pRecord->fTimeScale = 1.0f;
    pRecord->bTimeScalePitch = true;
    pRecord->fLookScale = 1.0f;

    lua_rawgeti(L, LUA_REGISTRYINDEX, s_lTemplateRef);
    CopyTable(L, -1, 2);
    lua_remove(L, -2);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "_G");
    lua_pushvalue(L, -1);
    lua_pushcclosure(L, LuaSafeLoad, 1);
    lua_setfield(L, -2, "load");
    lua_pushstring(L, pszModId);
    lua_pushcclosure(L, LuaSandboxedRequire, 1);
    lua_setfield(L, -2, "require");
    lua_pushstring(L, pszModId);
    lua_pushcclosure(L, LuaModPrint, 1);
    lua_setfield(L, -2, "print");
    // obm.storage reads and writes this mod's own files, whoever calls it.
    lua_getfield(L, -1, "obm");
    ModLuaBindStorage(L, pszModId);
    // Keep callbacks, definitions and reservations local to this mod.
    if (!s_pLauncherMod) {
        ModLuaRegisterMissionLibrary(L);
        pRecord->lInteractionsRef = ModLuaRegisterInteractions(L);
    }
    lua_pop(L, 1);
    pRecord->lEnvRef = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_newtable(L);
    pRecord->lModulesRef = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_newtable(L);
    pRecord->lFeaturesRef = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_newtable(L);
    pRecord->lExportsRef = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_newtable(L);
    pRecord->lSourcesRef = luaL_ref(L, LUA_REGISTRYINDEX);
    pRecord->lResetRef = LUA_NOREF;
    if (!s_pLauncherMod) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, pRecord->lEnvRef);
        if (!LoadModChunk(L, s_modStandard, sizeof(s_modStandard) - 1, "@obm/standard.lua", -1)) {
            ReportLuaError(pszModId, "standard library", lua_tostring(L, -1));
            lua_pop(L, 2);
            pRecord->bFailed = true;
            return 0;
        }
        lua_remove(L, -2);
        lua_pushcfunction(L, LuaObmError);
        lua_pushcfunction(L, LuaObmDebug);
        lua_rawgeti(L, LUA_REGISTRYINDEX, g_ModLua.lSharedRef);
        lua_pushcfunction(L, ResourceWinner);
        lua_pushcfunction(L, ResourceOrigin);
        lua_pushboolean(L, stagingOwner && !SDL_strcmp(stagingOwner, pszModId));
        lua_pushcfunction(L, ModLuaObserve);
        lua_pushcfunction(L, CallbackArity);
        ModFrontPushLibrary(L);
        if (!ProtectedCall(L, 9, 1, pszModId, "standard library")) {
            pRecord->bFailed = true;
            return 0;
        }
        pRecord->lResetRef = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    return pRecord;
}

ModContext *ModLuaCreateModEnvironment(lua_State *L, const char *pszModId)
{
    return CreateModEnvironment(L, pszModId);
}

// The template environment: the safe libraries and obm.
void BuildTemplateEnvironment(lua_State *L)
{
    static const luaL_Reg s_aSafeLibs[] = {
        { LUA_GNAME, luaopen_base },
        { LUA_COLIBNAME, luaopen_coroutine },
        { LUA_TABLIBNAME, luaopen_table },
        { LUA_STRLIBNAME, luaopen_string },
        { LUA_UTF8LIBNAME, luaopen_utf8 },
        { LUA_MATHLIBNAME, luaopen_math }
    };
    for (size_t i = 0; i < SDL_arraysize(s_aSafeLibs); i++) {
        luaL_requiref(L, s_aSafeLibs[i].name, s_aSafeLibs[i].func, 1);
        lua_pop(L, 1);
    }
    // No files, no bytecode: dofile and loadfile go, load and print are
    // replaced per mod, string.dump goes.
    lua_pushglobaltable(L);
    lua_pushnil(L);
    lua_setfield(L, -2, "dofile");
    lua_pushnil(L);
    lua_setfield(L, -2, "loadfile");
    lua_pushnil(L);
    lua_setfield(L, -2, "load");
    lua_pushcfunction(L, LuaSafeCollectGarbage);
    lua_setfield(L, -2, "collectgarbage");
    lua_pushcfunction(L, LuaSafeSetMetatable);
    lua_setfield(L, -2, "setmetatable");
    lua_getfield(L, -1, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
    // getmetatable("") gives false, so no mod can reach the shared string
    // library through the string metatable.
    lua_pushliteral(L, "");
    if (lua_getmetatable(L, -1)) {
        lua_pushboolean(L, 0);
        lua_setfield(L, -2, "__metatable");
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    if (s_pLauncherMod) {
        lua_newtable(L);
        ModLuaRegisterStorage(L, true);
        lua_setglobal(L, "obm");
    } else {
        RegisterObmGlobals(L);
    }
    lua_pop(L, 1);
    lua_pushglobaltable(L);
    s_lTemplateRef = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_newtable(L);
    g_ModLua.lSharedRef = luaL_ref(L, LUA_REGISTRYINDEX);
}

SModJson *ModLuaLauncherPage(const SModInfo *pMod, const char *pszAction)
{
    if (!pMod || g_ModLua.bInitialized || g_ModLua.L)
        return 0;
    size_t lSize = 0;
    void *pCode = ModPackageReadFile(pMod->pPackage, pMod->szLauncherEntry, &lSize);
    if (!pCode)
        return 0;
    g_ModLua.lCurrentMod = -1;
    lua_State *L = ModLuaNewState();
    if (!L) {
        SDL_free(pCode);
        return 0;
    }
    g_ModLua.L = L;
    s_pLauncherMod = pMod;
    BuildTemplateEnvironment(L);
    ModContext *pRecord = CreateModEnvironment(L, pMod->szId);
    lua_rawgeti(L, LUA_REGISTRYINDEX, pRecord->lEnvRef);
    SModJson *pPage = 0;
    if (LoadModChunk(L, static_cast<const char *>(pCode), lSize, pMod->szLauncherEntry, -1)) {
        lua_pushstring(L, pszAction);
        if (ProtectedCall(L, 1, 1, pMod->szId, "launcher") && lua_istable(L, -1)) {
            bool bTooLarge = false;
            pPage = ModLuaToJson(L, -1, &bTooLarge);
            if (bTooLarge) {
                ModJsonFree(pPage);
                pPage = 0;
            }
        }
    } else {
        ReportLuaError(pMod->szId, "launcher", lua_tostring(L, -1));
    }
    SDL_free(pCode);
    lua_close(L);
    s_pLauncherMod = 0;
    s_lTemplateRef = LUA_NOREF;
    SDL_zero(g_ModLua);
    return pPage;
}

static bool RunEntry(const SModInfo &info, ModContext &mod)
{
    auto L = g_ModLua.L;
    size_t size = 0;
    void *code = ModPackageReadFile(info.pPackage, info.szLuaEntry, &size);
    if (!code) {
        ReportLuaError(info.szId, "load", "the entry script is missing");
        return false;
    }
    char chunk[256];
    SDL_snprintf(chunk, sizeof(chunk), "@%s/%s", info.szId, info.szLuaEntry);
    lua_rawgeti(L, LUA_REGISTRYINDEX, mod.lEnvRef);
    bool loaded = LoadModChunk(L, static_cast<const char *>(code), size, chunk, -1);
    SDL_free(code);
    lua_remove(L, -2);
    if (!loaded) {
        ReportLuaError(info.szId, "load", lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    return ProtectedCall(L, 0, 0, info.szId, "load");
}

static bool DependenciesReady(const SModInfo &info)
{
    for (int i = 0; i < info.lDependencyCount; ++i) {
        auto dep = FindModRecord(info.aszDependencies[i]);
        if (dep && dep->bFailed) {
            char error[128];
            SDL_snprintf(error, sizeof(error), "required package %s failed", dep->szId);
            ReportLuaError(info.szId, "dependencies", error);
            return false;
        }
    }
    return true;
}

static bool LoadEntry(const SModInfo &info)
{
    auto mod = CreateModEnvironment(g_ModLua.L, info.szId);
    if (!mod || !DependenciesReady(info) || !RunEntry(info, *mod)) {
        if (mod)
            mod->bFailed = true;
        ModLuaClearOwner(info.szId);
        return false;
    }
    SDL_Log("mods: loaded Lua mod '%s' (%s)%s", info.szName, info.szId, info.bArchive ? " [zip]" : " [folder]");
    return true;
}

void ModLuaResetLibrary(ModContext &mod, bool closing)
{
    auto L = g_ModLua.L;
    const int refs[] = { mod.lInteractionsRef, mod.lResetRef };
    for (int ref : refs) {
        if (!L || ref <= 0)
            continue;
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        lua_pushboolean(L, closing);
        ProtectedCall(L, 1, 0, mod.szId, "cleanup");
    }
}

void ModLuaResetLibraries(bool closing)
{
    for (int i = g_ModLua.lModCount - 1; i >= 0; --i)
        ModLuaResetLibrary(g_ModLua.aMods[i], closing);
}

enum class ModNotification { Loaded,
    Failed,
    Reloaded };
static void NotifyMod(ModNotification event, const ModContext &mod)
{
    lua_pushstring(g_ModLua.L, mod.szId);
    switch (event) {
    case ModNotification::Loaded:
        FireEvent("mod_loaded", 1);
        break;
    case ModNotification::Failed:
        FireEvent("mod_failed", 1);
        break;
    case ModNotification::Reloaded:
        FireEvent("mod_reloaded", 1);
        break;
    }
}

static void InitEntry(const SModInfo &info, ModContext &mod)
{
    if (mod.bFailed)
        return;
    if (!DependenciesReady(info)) {
        mod.bFailed = true;
        ModLuaClearOwner(info.szId);
        return;
    }
    FireEvent("init", 0, info.szId);
}

void ModLuaInitializeEntries()
{
    // A provider must finish init before any dependent starts its init,
    // irrespective of listener priority.
    for (int i = 0; i < ModManagerActiveOrderCount(); ++i) {
        auto info = ModManagerActiveOrderGet(i);
        if (info && info->szLuaEntry[0] && LoadEntry(*info))
            InitEntry(*info, *FindModRecord(info->szId));
    }
    for (int i = 0; i < g_ModLua.lModCount; ++i) {
        auto &mod = g_ModLua.aMods[i];
        if (!ModLuaFindActiveMod(mod.szId))
            continue;
        if (mod.bFailed)
            NotifyMod(ModNotification::Failed, mod);
        else
            NotifyMod(ModNotification::Loaded, mod);
    }
}

// Staging keeps the previous environment, module cache and registrations
// rooted. Engine mutations outside the managed pools and disk writes are
// immediate. The new environment never shares registry references with it.
static bool ReplaceEntry(const SModInfo &info, ModContext &mod)
{
    const char *id = info.szId;
    ModContext old = mod;
    g_ModLua.bStagedPause = old.bPause;
    ModLuaSwapBindings(id);
    SDL_zero(mod);
    SDL_strlcpy(mod.szId, id, sizeof(mod.szId));
    mod.lEnvRef = LUA_NOREF;
    auto &mission = g_ModLua.LevelMission;
    const bool level = mission.bLoaded && !SDL_strcmp(mission.szModId, id);
    auto staged = mission;
    staged.lEnvRef = LUA_NOREF;
    stagingOwner = id;
    if (info.szLuaEntry[0] && LoadEntry(info))
        InitEntry(info, mod);
    if (!mod.bFailed && level && !ModLuaStageMission(info, staged)) {
        mod.bFailed = true;
        ModLuaClearOwner(id);
    }
    stagingOwner = nullptr;
    if (mod.bFailed || mod.lEnvRef == LUA_NOREF) {
        g_ModLua.bStagedPause = false;
        ModLuaSwapBindings(id);
        if (!old.bFailed) {
            char error[sizeof(mod.szLastError)];
            SDL_strlcpy(error, mod.szLastError, sizeof(error));
            mod = old;
            ReportLuaError(id, "reload rolled back", error);
        }
        ModLuaUpdateVisibility();
        ModLuaUpdateScales();
        NotifyMod(ModNotification::Failed, mod);
        return false;
    }

    if (mod.lResetRef > 0) {
        lua_rawgeti(g_ModLua.L, LUA_REGISTRYINDEX, mod.lResetRef);
        lua_pushliteral(g_ModLua.L, "commit");
        ProtectedCall(g_ModLua.L, 1, 0, id, "commit");
    }
    auto replacement = mod;
    g_ModLua.bStagedPause = replacement.bPause;
    ModLuaSwapBindings(id);
    mod = old;
    if (!old.bFailed)
        FireEvent("shutdown", 0, id);
    if (level) {
        luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, mission.lEnvRef);
        mission = staged;
    }
    ModLuaClearOwner(id);
    ModLuaSwapBindings(id);
    mod = replacement;
    g_ModLua.bStagedPause = false;
    ModLuaUpdateVisibility();
    ModLuaUpdateScales();
    return true;
}

static bool ReloadRequested(const SModInfo &info, const bool *pending)
{
    auto requested = [&](const char *id) {
        auto index = ModLuaFindModIndex(id);
        return index >= 0 && pending[index];
    };
    if (requested(info.szId) || requested(info.szLuaLibrary))
        return true;
    for (int i = 0; i < info.lDependencyCount; ++i)
        if (requested(info.aszDependencies[i]))
            return true;
    for (int i = 0; i < info.lOptionalCount; ++i)
        if (requested(info.aszOptional[i]))
            return true;
    return false;
}

void ModLuaReloadPending()
{
    auto &s = g_ModLua;
    if (!s.L || s.lCallDepth)
        return;
    ModLuaWatchFiles();
    bool pending[MOD_LUA_MAX_MODS] = {};
    bool any = false;
    for (int i = 0; i < s.lModCount; ++i) {
        pending[i] = s.aMods[i].bReloadRequested;
        any |= pending[i];
        s.aMods[i].bReloadRequested = false;
    }
    if (!any)
        return;
    for (int i = 0; i < ModManagerActiveOrderCount(); ++i) {
        auto info = ModManagerActiveOrderGet(i);
        auto index = ModLuaFindModIndex(info->szId);
        if (index < 0 || !ReloadRequested(*info, pending))
            continue;
        auto &mod = s.aMods[index];
        bool mission = s.LevelMission.bLoaded && !SDL_strcmp(s.LevelMission.szModId, info->szId);
        if (!info->szLuaEntry[0] && !mission)
            continue;
        pending[index] = ReplaceEntry(*info, mod);
        if (!pending[index])
            continue;
        NotifyMod(ModNotification::Reloaded, mod);
        if (!s.bSceneLoadedFired)
            continue;
        auto notify = [&](const char *name) {
            lua_pushstring(s.L, s.szLastScene);
            FireEvent(name, 1, info->szId);
        };
        notify("hot_reload");
        notify("scene_loaded");
        if (s.bInventoryReady)
            notify("inventory_ready");
        if (s.bMissionReady) {
            lua_pushstring(s.L, s.szLastScene);
            lua_pushboolean(s.L, s.bReadyPeople);
            FireEvent("mission_ready", 2, info->szId);
        }
    }
}
