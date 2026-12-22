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

void ModLuaClearCoroutines(const char *owner, bool level)
{
    int32 kept = 0;
    for (int32 i = 0; i < g_ModLua.lCoroutineCount; ++i) {
        auto &entry = g_ModLua.aCoroutines[i];
        if ((level && entry.bLevel) || (owner && !SDL_strcmp(owner, entry.szModId))) {
            luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, entry.lThreadRef);
            luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, entry.lSelfRef);
            luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, entry.lDefRef);
        } else
            g_ModLua.aCoroutines[kept++] = entry;
    }
    g_ModLua.lCoroutineCount = kept;
}

static void ClearLevelRegistrations()
{
    ModLuaTasksClearLevel();
    ModLuaClearDevTasks(nullptr);
    ModLuaClearCoroutines(nullptr, true);
    ModLuaSweep(nullptr, false, true);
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
    ClearLevelRegistrations();
    if (Mission.lEnvRef != LUA_NOREF && Mission.lEnvRef != LUA_REFNIL)
        luaL_unref(L, LUA_REGISTRYINDEX, Mission.lEnvRef);
    SDL_Log("mods: level mission %s of '%s' unloaded", Mission.szFile, Mission.szLevelId);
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

// Runs the mission file of a level whose scene has not been opened, for `read`
// to see what the file has defined. What it registered and what the mod's
// library keeps for it go again, as when the scene is left.
void ModLuaPreviewMission(const SModLevelDef &level, int (*read)(lua_State *))
{
    lua_State *L = g_ModLua.L;
    const SModInfo *pMod = ModLuaFindActiveMod(level.szModId);
    if (!L || !pMod || !pMod->pPackage)
        return;
    ModLuaLevelMissionUnload();
    SLuaLevelMission Mission;
    SDL_zero(Mission);
    Mission.lEnvRef = LUA_NOREF;
    SDL_strlcpy(Mission.szLevelId, level.szId, sizeof(Mission.szLevelId));
    SDL_strlcpy(Mission.szModId, level.szModId, sizeof(Mission.szModId));
    SDL_strlcpy(Mission.szFile, level.szMission, sizeof(Mission.szFile));
    SDL_strlcpy(Mission.szScene, "its briefing", sizeof(Mission.szScene));
    if (ModLuaStageMission(*pMod, Mission)) {
        lua_pushcfunction(L, read);
        ProtectedCall(L, 0, 0, level.szModId, "level briefing");
        luaL_unref(L, LUA_REGISTRYINDEX, Mission.lEnvRef);
    }
    ClearLevelRegistrations();
    if (ModContext *pRecord = FindModRecord(level.szModId))
        ModLuaResetLibrary(*pRecord, false);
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
    if (!ModLuaStageMission(*pMod, Mission))
        ClearLevelRegistrations();
}

// During reload keep the current mission and its registry entry rooted until
// the replacement entry, init and mission have all completed successfully.
bool ModLuaStageMission(const SModInfo &info, SLuaLevelMission &Mission)
{
    auto L = g_ModLua.L;
    auto pMod = &info;
    ModContext *pRecord = ModLuaCreateModEnvironment(L, pMod->szId);
    if (!pRecord) {
        ReportLuaError(pMod->szId, "level mission", "too many Lua environments");
        return false;
    }
    size_t lSize = 0;
    void *pCode = ModPackageReadFile(pMod->pPackage, Mission.szFile, &lSize);
    if (!pCode) {
        ReportLuaError(pMod->szId, "level mission", "the mission file is missing from the mod");
        return false;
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
    SDL_snprintf(szChunk, sizeof(szChunk), "@%s/%s", pMod->szId, Mission.szFile);
    const bool bLoaded = LoadModChunk(L, static_cast<const char *>(pCode), lSize, szChunk, -1);
    SDL_free(pCode);
    lua_remove(L, -2);
    if (!bLoaded) {
        ReportLuaError(pMod->szId, "level mission", lua_tostring(L, -1));
        lua_pop(L, 1);
        luaL_unref(L, LUA_REGISTRYINDEX, Mission.lEnvRef);
        Mission.lEnvRef = LUA_NOREF;
        return false;
    }
    const bool bOuterScope = g_ModLua.bLevelScope;
    g_ModLua.bLevelScope = true;
    const bool bOk = ProtectedCall(L, 0, 0, pMod->szId, "level mission");
    g_ModLua.bLevelScope = bOuterScope;
    SDL_Log("mods: level mission %s of '%s' %s for scene %s", Mission.szFile, Mission.szLevelId,
        bOk ? "loaded" : "failed", Mission.szScene);
    if (!bOk) {
        luaL_unref(L, LUA_REGISTRYINDEX, Mission.lEnvRef);
        Mission.lEnvRef = LUA_NOREF;
    }
    return bOk;
}
