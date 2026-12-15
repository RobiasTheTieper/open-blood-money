// Level missions: a custom level's mission logic in Lua (docs/modding/levels/mission-script.md).
//
// A level entry in mod.json may name a Lua file as its "mission". The file runs
// only while that level's scene is loaded: it is loaded with the scene's first
// script (so a script replacement it registers applies to the scene), in an
// environment of its own whose globals fall back to the mod's, and everything
// it or its callbacks register (listeners, message and API hooks, script
// replacements and disabled scripts) is removed when the scene goes.
// modluamissionlibrary.cpp implements the public mission helpers.

#include "engine/mods/_sdl/modluastate.h"

// Removes the entries a level mission registered from one of the runtime's tables.
template <class T, class F> static void RemoveLevelEntries(T *pEntries, int32 *plCount, F IsLevel, int32 *plRemoved)
{
    int32 lKept = 0;
    for (int32 i = 0; i < *plCount; i++) {
        if (IsLevel(pEntries[i])) {
            (*plRemoved)++;
            continue;
        }
        if (lKept != i)
            pEntries[lKept] = pEntries[i];
        lKept++;
    }
    *plCount = lKept;
}

void ModLuaLevelMissionUnload()
{
    SLuaLevelMission &Mission = g_ModLua.LevelMission;
    lua_State *L = g_ModLua.L;
    if (!Mission.bLoaded || !L)
        return;
    // Not while Lua runs: a listener being called could be removed under it.
    if (g_ModLua.lCallDepth > 0) {
        Mission.bUnloadPending = true;
        return;
    }
    ModLuaTasksClearLevel();
    int32 lRemoved = 0;
    RemoveLevelEntries(g_ModLua.aListeners, &g_ModLua.lListenerCount, [L](SLuaListener &E) {
        if (E.Callback.bLevel)
            ReleaseCallback(L, &E.Callback);
        return E.Callback.bLevel; }, &lRemoved);
    RemoveLevelEntries(g_ModLua.aMsgHooks, &g_ModLua.lMsgHookCount, [L](SLuaMessageHook &E) {
        if (E.Callback.bLevel)
            ReleaseCallback(L, &E.Callback);
        return E.Callback.bLevel; }, &lRemoved);
    RemoveLevelEntries(g_ModLua.aApiHooks, &g_ModLua.lApiHookCount, [L](SLuaApiHook &E) {
        if (E.Callback.bLevel)
            ReleaseCallback(L, &E.Callback);
        return E.Callback.bLevel; }, &lRemoved);
    RemoveLevelEntries(g_ModLua.aCoroutines, &g_ModLua.lCoroutineCount, [L](SLuaCoroutineInstance &E) {
        if (E.bLevel) {
            luaL_unref(L, LUA_REGISTRYINDEX, E.lThreadRef);
            luaL_unref(L, LUA_REGISTRYINDEX, E.lSelfRef);
        }
        return E.bLevel; }, &lRemoved);
    RemoveLevelEntries(g_ModLua.aReplacements, &g_ModLua.lReplacementCount, [L](SLuaScriptReplacement &E) {
        if (E.Table.bLevel)
            ReleaseCallback(L, &E.Table);
        return E.Table.bLevel; }, &lRemoved);
    RemoveLevelEntries(g_ModLua.aDisabled, &g_ModLua.lDisabledCount, [](SLuaDisabledScript &E) { return E.bLevel; }, &lRemoved);
    RemoveLevelEntries(g_ModLua.aDebugTabs, &g_ModLua.lDebugTabCount, [L](SLuaDebugTab &E) {
        if (E.Callback.bLevel)
            ReleaseCallback(L, &E.Callback);
        return E.Callback.bLevel; }, &lRemoved);
    if (Mission.lEnvRef != LUA_NOREF && Mission.lEnvRef != LUA_REFNIL)
        luaL_unref(L, LUA_REGISTRYINDEX, Mission.lEnvRef);
    SDL_Log("mods: level mission %s of '%s' unloaded (%d registrations removed)", Mission.szFile, Mission.szLevelId,
        lRemoved);
    SDL_zero(Mission);
    Mission.lEnvRef = LUA_NOREF;
}

void ModLuaLevelMissionSceneUnloaded()
{
    if (g_ModLua.LevelMission.bLoaded && g_ModLua.LevelMission.bSceneSeen)
        ModLuaLevelMissionUnload();
}

void ModLuaLevelMissionScriptsUnloaded()
{
    if (g_ModLua.LevelMission.bLoaded)
        g_ModLua.LevelMission.bScriptsUnloaded = true;
}

void ModLuaLevelMissionEnsure(bool bSceneLoaded)
{
    lua_State *L = g_ModLua.L;
    SLuaLevelMission &Mission = g_ModLua.LevelMission;
    if (!L)
        return;
    if (Mission.bUnloadPending && g_ModLua.lCallDepth == 0)
        ModLuaLevelMissionUnload();
    // The mission of the custom level being played, when the scene loading is
    // that level's.
    const SModLevelDef *pLevel = ModManagerActiveCustomLevel();
    char szScene[128];
    char szLevelScene[128];
    szScene[0] = 0;
    if (g_pEngineData)
        SceneBaseName(g_pEngineData->GetSceneName(), szScene, sizeof(szScene));
    bool bWanted = false;
    if (pLevel && pLevel->szMission[0] && szScene[0]) {
        SceneBaseName(pLevel->szBaseScene, szLevelScene, sizeof(szLevelScene));
        bWanted = SDL_strcasecmp(szScene, szLevelScene) == 0;
    }
    if (Mission.bLoaded) {
        const bool bSame = bWanted && SDL_strcasecmp(Mission.szLevelId, pLevel->szId) == 0 &&
            SDL_strcasecmp(Mission.szModId, pLevel->szModId) == 0 &&
            SDL_strcasecmp(Mission.szScene, szScene) == 0;
        // The same scene, or the frame loop catching up with a mission that
        // loaded with the scene's scripts.
        if (bSame && (!Mission.bScriptsUnloaded || bSceneLoaded)) {
            if (bSceneLoaded)
                Mission.bSceneSeen = true;
            return;
        }
        ModLuaLevelMissionUnload();
        if (Mission.bLoaded)
            return;
    }
    if (!bWanted)
        return;
    SDL_strlcpy(Mission.szLevelId, pLevel->szId, sizeof(Mission.szLevelId));
    SDL_strlcpy(Mission.szModId, pLevel->szModId, sizeof(Mission.szModId));
    SDL_strlcpy(Mission.szScene, szScene, sizeof(Mission.szScene));
    SDL_strlcpy(Mission.szFile, pLevel->szMission, sizeof(Mission.szFile));
    Mission.bLoaded = true;
    Mission.bSceneSeen = bSceneLoaded;
    Mission.lEnvRef = LUA_NOREF;
    // A mission that fails to load stays "loaded" for its scene, so it is not
    // tried again with every script.
    const SModInfo *pMod = ModLuaFindActiveMod(pLevel->szModId);
    if (!pMod || !pMod->pPackage) {
        ReportLuaError(pLevel->szModId, "level mission", "the level's mod is not active");
        return;
    }
    SLuaModRecord *pRecord = ModLuaCreateModEnvironment(L, pMod->szId);
    if (!pRecord) {
        ReportLuaError(pMod->szId, "level mission", "too many Lua environments");
        return;
    }
    size_t lSize = 0;
    void *pCode = ModPackageReadFile(pMod->pPackage, pLevel->szMission, &lSize);
    if (!pCode) {
        ReportLuaError(pMod->szId, "level mission", "the mission file is missing from the mod");
        return;
    }
    // The mission's globals are its own; reads fall back to the mod's.
    lua_newtable(L);
    lua_newtable(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, pRecord->lEnvRef);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    lua_pushvalue(L, -1);
    Mission.lEnvRef = luaL_ref(L, LUA_REGISTRYINDEX);
    char szChunk[256];
    SDL_snprintf(szChunk, sizeof(szChunk), "@%s/%s", pMod->szId, pLevel->szMission);
    const bool bLoaded = LoadModChunk(L, static_cast<const char *>(pCode), lSize, szChunk, -1);
    SDL_free(pCode);
    lua_remove(L, -2);
    if (!bLoaded) {
        ReportLuaError(pMod->szId, "level mission", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    const bool bOuterScope = g_ModLua.bLevelScope;
    g_ModLua.bLevelScope = true;
    const bool bOk = ProtectedCall(L, 0, 0, pMod->szId, "level mission");
    g_ModLua.bLevelScope = bOuterScope;
    SDL_Log("mods: level mission %s of '%s' %s for scene %s", pLevel->szMission, pLevel->szId,
        bOk ? "loaded" : "failed", szScene);
}
