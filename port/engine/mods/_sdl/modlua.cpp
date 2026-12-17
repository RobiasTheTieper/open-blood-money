// Game lifecycle and per-frame updates for the Lua runtime.
#include "engine/debug/_sdl/debugserversdl.h"
#include "engine/mods/_sdl/modlualibrary.h"
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "engine/mods/_sdl/modluainstinct.h"
#include "engine/system/_sdl/portstring.h"

SModLuaState g_ModLua;
SLuaSceneScripts g_ModLuaSceneScripts;

ZHM3GameData *HM3Game()
{
    return g_pGameData ? static_cast<ZHM3GameData *>(g_pGameData) : 0;
}

ZHitman3 *ModHitman()
{
    ZHM3GameData *pGame = HM3Game();
    return pGame ? pGame->GetHitman() : 0;
}

bool IsGameplayScene(const char *pszScene)
{
    if (!pszScene || !pszScene[0])
        return false;
    return SDL_strcasestr(pszScene, "_main") != 0 && SDL_strcasestr(pszScene, "hideout") == 0;
}

void SceneBaseName(const char *pszScene, char *pszOut, size_t lSize)
{
    pszOut[0] = 0;
    if (!pszScene)
        return;
    const char *pszBase = PortBaseName(pszScene);
    size_t lLen = 0;
    while (pszBase[lLen] && pszBase[lLen] != '.' && pszBase[lLen] != ';' && lLen + 1 < lSize) {
        pszOut[lLen] = pszBase[lLen];
        lLen++;
    }
    pszOut[lLen] = 0;
}

void ClearCoroutines()
{
    if (g_ModLua.L) {
        for (int32 i = 0; i < g_ModLua.lCoroutineCount; i++) {
            luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, g_ModLua.aCoroutines[i].lThreadRef);
            luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, g_ModLua.aCoroutines[i].lSelfRef);
            luaL_unref(g_ModLua.L, LUA_REGISTRYINDEX, g_ModLua.aCoroutines[i].lDefRef);
        }
    }
    g_ModLua.lCoroutineCount = 0;
}

static void ClearSceneLuaState()
{
    g_ModLua.bSceneLoadedFired = false;
    g_ModLua.szLastScene[0] = 0;
}

void ModRuntimeInit()
{
    if (g_ModLua.bInitialized)
        return;
    SDL_zero(g_ModLua);
    g_ModLua.bInitialized = true;
    g_ModLua.lCurrentMod = -1;
    g_ModLua.fTimeScale = 1.0f;
    g_ModLua.fPitchTimeScale = 1.0f;
    g_ModLua.fLookScale = 1.0f;
    g_ModLua.lSkipIntros = -1;
    g_ModLua.fFovScale = 1.0f;
    g_ModLua.lNearestAction = -1;
    g_ModLua.bAutoSlowMoPitch = true;
    SDL_strlcpy(g_ModLua.szContractDraftTitle, "Custom Contract", sizeof(g_ModLua.szContractDraftTitle));
    for (int32 i = 0; i < MOD_LUA_MAX_PROJECTILES; i++)
        g_ModLua.aProjectiles[i].lOnHitRef = LUA_NOREF;
    // Safe mode runs the built-in mods only, and none of them may be on.
    if (ModManagerSafeMode() && ModManagerActiveCount() == 0 && !DebugServerRunning())
        return;
    g_ModLua.L = ModLuaNewState();
    if (!g_ModLua.L) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "mods: failed to create the Lua state");
        return;
    }
    BuildTemplateEnvironment(g_ModLua.L);
    ModLuaCreateModEnvironment(g_ModLua.L, MOD_LUA_CONSOLE_ID);
    if (ModManagerActiveCount() > 0)
        ModLuaInitializeEntries();
}

static void MissionLeaving(bool bShutdown)
{
    if (!g_ModLua.L || !g_ModLua.bSceneLoadedFired || !IsGameplayScene(g_ModLua.szLastScene) || g_ModLua.bReloading)
        return;
    char szNext[128] = {};
    if (!bShutdown && g_pEngineData && g_pEngineData->m_pScene && g_pEngineData->m_pScene->m_Changing)
        SceneBaseName(g_pEngineData->m_pScene->GetSceneName(), szNext, sizeof(szNext));
    const bool bRestart = !SDL_strcasecmp(szNext, g_ModLua.szLastScene);
    if (bRestart) {
        lua_pushstring(g_ModLua.L, g_ModLua.szLastScene);
        FireEvent("mission_restarting", 1);
    }
    const bool bQuit = bShutdown || (g_pSysInterface && g_pSysInterface->m_bQuit);
    lua_pushstring(g_ModLua.L, bRestart ? "restart" : bQuit ? "quit"
                                                            : "transition");
    lua_pushstring(g_ModLua.L, g_ModLua.szLastScene);
    FireEvent("mission_leaving", 2);
}

void ModRuntimeShutdown()
{
    if (!g_ModLua.bInitialized)
        return;
    MissionLeaving(true);
    // Listeners still run during "shutdown", so everything they can touch
    // stays valid until it has fired.
    if (g_ModLua.L)
        FireEvent("shutdown", 0);
    ModLuaResetLibraries(true);
    ModLuaPropertiesReset();
    ModLuaReleaseFonts(nullptr);
    g_pScriptCallHook = 0;
    ModLuaGameShutdown();
    PortModHudShutdownGpu();
    SoundModStopAll();
    ModNetClose(0);
    // The meshes built from a mod's .glb must not outlive its replacements: a
    // prim drawn without one pairs its own lit vertices with the cached .glb
    // indices (a hot reload left them so).
    const bool bHadModels = ModModelsRegisteredCount() > 0;
    ModModelsClear();
    if (bHadModels)
        ModLuaModelsChanged();
    ModPropsClear();
    ReleaseApiStrings();
    if (g_ModLua.L) {
        ModLuaDevShutdown();
        ModLuaTasksClear();
        ModLuaControlReset();
        ClearCoroutines();
        ClearSceneLuaState();
        lua_close(g_ModLua.L);
        g_ModLua.L = 0;
    }
    for (int32 i = 0; i < MOD_LUA_MAX_GHOSTS; i++) {
        SDL_free(g_ModLua.aGhosts[i].pFrames);
        g_ModLua.aGhosts[i].pFrames = 0;
        g_ModLua.aGhosts[i].lFrameCount = 0;
    }
    for (auto &mod : g_ModLua.aMods)
        SDL_free(mod.pRecFrames);
    ModLuaEventsReset();
    ModLuaDynamicsReset();
    ModLuaInterceptReset();
    SDL_zero(g_ModLua);
}

void ModRuntimeReload()
{
    SDL_Log("mods: hot-reloading Lua mods...");
    char szCurrentScene[128];
    szCurrentScene[0] = 0;
    bool bWasLoaded = g_pEngineData && g_pEngineData->m_pScene && g_pEngineData->m_pScene->m_Loaded;
    if (bWasLoaded)
        SceneBaseName(g_pEngineData->GetSceneName(), szCurrentScene, sizeof(szCurrentScene));
    bool watchFiles = g_ModLua.bWatchFiles;
    g_ModLua.bReloading = true;
    ModRuntimeShutdown();
    ModManagerRefresh();
    ModRuntimeInit();
    g_ModLua.bWatchFiles = watchFiles;
    if (g_ModLua.L && bWasLoaded && szCurrentScene[0]) {
        SDL_strlcpy(g_ModLua.szLastScene, szCurrentScene, sizeof(g_ModLua.szLastScene));
        g_ModLua.bSceneLoadedFired = true;
        // The level's mission runs again in the new state; a script it
        // replaces stays the original until the scene loads again.
        ModLuaLevelMissionEnsure(true);
        lua_pushstring(g_ModLua.L, szCurrentScene);
        FireEvent("hot_reload", 1);
        lua_pushstring(g_ModLua.L, szCurrentScene);
        FireEvent("scene_loaded", 1);
    }
}

void ModWorldQueueAction(int slot)
{
    if (!g_ModLua.L || slot < 0 || slot >= MOD_LUA_MAX_ACTIONS)
        return;
    SModContextAction &a = g_ModLua.aActions[slot];
    if (a.bActive && a.bEnabled && a.lBinding == MOD_ACTION_MENU)
        a.bFired = true;
}

void ModRuntimeSceneUnload()
{
    MissionLeaving(false);
    g_ModLua.bInventoryReady = false;
    g_ModLua.bMissionReady = false;
    g_ModLua.lReadyFrames = 0;
    ModLuaMenuSceneUnload();
    if (!g_ModLua.L) {
        ClearSceneLuaState();
        return;
    }
    if (g_ModLua.bSceneLoadedFired) {
        lua_pushstring(g_ModLua.L, g_ModLua.szLastScene);
        FireEvent("scene_unload", 1);
    }
    ModLuaTasksClear();
    ModLuaSweep(nullptr, true);
    ModLuaResetLibraries(false);
    ModLuaPropertiesReset();
    ModLuaDevSceneUnload();
    g_ModLua.bCustomMissionRules = false;
    g_ModLua.fSceneElapsed = 0.0f;
    ModLuaEventsReset();
    ModLuaDynamicsReset();
    ModLuaInterceptReset();
    ModLuaGameReset();
    ModLuaControlReset();
    g_ModLua.fFovScale = 1.0f;
    g_ModLua.fShakeTimer = 0.0f;
    g_ModLua.bLightTint = false;
    g_ModLua.bBlackout = false;
    g_ModLua.bFlashlight = false;
    g_ModLua.lWeatherType = 0;
    g_ModLua.fDialogTimer = 0.0f;
    g_ModLua.lNearestAction = -1;
    for (auto &mod : g_ModLua.aMods) {
        mod.bRecordingGhost = false;
        mod.lRecCount = 0;
    }
    SDL_zero(g_ModLua.Atmosphere);
    SDL_zero(g_ModLua.Shader);
    SDL_zero(g_ModLua.aPatrols);
    for (int32 i = 0; i < MOD_LUA_MAX_ACTIONS; i++) {
        if (g_ModLua.aActions[i].bActive)
            ReleaseCallback(g_ModLua.L, &g_ModLua.aActions[i].Callback);
        SDL_zero(g_ModLua.aActions[i]);
    }
    ClearProjectiles(g_ModLua.L);
    for (int32 i = 0; i < MOD_LUA_MAX_GHOSTS; i++) {
        SDL_free(g_ModLua.aGhosts[i].pFrames);
        SDL_zero(g_ModLua.aGhosts[i]);
    }
    ModModelsClear();
    ModPropsClear();
    ModDraw3DClear();
    SDL_zero(g_ModLua.aDynLights);
    SoundModStopEmitters();
    SDL_zero(g_ModLua.aAiTags);
    g_ModLua.bCamOverride = false;
    ClearSceneLuaState();
    // The level's mission heard scene_unload; now it goes.
    ModLuaLevelMissionSceneUnloaded();
}

void ModRuntimeFrame()
{
    float fDt = g_pSysInterface ? static_cast<float>(g_pSysInterface->DeltaFrameTime) : (1.0f / 60.0f);
    // A paused game reports no time; a long hitch counts as a quarter second.
    if (!(fDt > 0.0f))
        fDt = 0.0f;
    else if (fDt > 0.25f)
        fDt = 0.25f;
    ModLuaTasksBeginFrame(fDt);
    ModWorldFrame();
    if (!g_ModLua.bInitialized || !g_ModLua.L)
        return;
    ModLuaMenuFrame();
    // Handle live hot-reload requested via [F12] console or obm.reload().
    if (g_ModLua.bPendingHotReload) {
        const bool bWasConsole = g_ModLua.bConsoleOpen;
        g_ModLua.bPendingHotReload = false;
        ModRuntimeReload();
        g_ModLua.bConsoleOpen = bWasConsole;
        ConsoleAddLog("[hot-reload] reloaded %d active mod(s)", ModManagerActiveCount());
        if (!g_ModLua.L)
            return;
    }
    ModLuaSweep();
    ModLuaReloadPending();
    if (g_ModLua.LevelMission.bUnloadPending)
        ModLuaLevelMissionUnload();
    // The last frame has been submitted: what was dropped while it was drawn
    // can go now.
    ModGlbReleaseDeferred();
    // The last frame's picture is complete: take the snapshots asked for.
    ModLuaHudSnapshotsFrame();
    if (g_ModLua.bMeshCachePending)
        ModLuaModelsChanged();
    // The previous frame's timings are complete: the frame loop, hud_draw and
    // ui_draw have all run.
    ModLuaProfileEndFrame();
    SModLuaRuntimeTimer RuntimeTimer;
    ModDraw3DClear();
    ModLuaGameFrameBegin();
    // Slowed time lowers the pitch of the game's audio (the time scales whose
    // pitch follows them).
    if (g_ModLua.bAutoSlowMoPitch) {
        const float fScale = g_ModLua.fPitchTimeScale;
        float fPitch = fScale < 0.98f ? SDL_clamp(0.48f + 0.52f * fScale, 0.45f, 1.0f) : 1.0f;
        SoundModSetPitchScale(fPitch);
    }
    // Track edge-triggered keyboard presses for obm.input.just_pressed().
    int lNumKeys = 0;
    const bool *pKeys = SDL_GetKeyboardState(&lNumKeys);
    if (pKeys) {
        const int lCap = lNumKeys < SDL_SCANCODE_COUNT ? lNumKeys : SDL_SCANCODE_COUNT;
        for (int k = 0; k < lCap; k++) {
            const bool bDown = pKeys[k] || InputScriptKeyDown(static_cast<SDL_Scancode>(k));
            g_ModLua.abJustPressed[k] = bDown && !g_ModLua.abPrevKeys[k];
            g_ModLua.abPrevKeys[k] = bDown;
        }
    }
    // A scene counts as loaded once ZScene::m_Loaded is set.
    const bool bLoaded = g_pEngineData && g_pEngineData->m_pScene && g_pEngineData->m_pScene->m_Loaded;
    if (!bLoaded) {
        if (g_ModLua.bSceneLoadedFired)
            ModRuntimeSceneUnload();
        return;
    }
    char szScene[128];
    SceneBaseName(g_pEngineData->GetSceneName(), szScene, sizeof(szScene));
    const bool bSceneLoaded = !g_ModLua.bSceneLoadedFired || SDL_strcasecmp(szScene, g_ModLua.szLastScene) != 0;
    if (bSceneLoaded) {
        if (g_ModLua.bSceneLoadedFired)
            ModRuntimeSceneUnload();
        SDL_strlcpy(g_ModLua.szLastScene, szScene, sizeof(g_ModLua.szLastScene));
        g_ModLua.bSceneLoadedFired = true;
        g_ModLua.fSceneElapsed = 0.0f;
        // Normally loaded with the scene's first script; a scene without
        // scripts gets its mission here.
        ModLuaLevelMissionEnsure(true);
        lua_pushstring(g_ModLua.L, szScene);
        FireEvent("scene_loaded", 1);
    }
    // After scene_loaded, so a hold asked for there locks 47 this frame.
    ModLuaHoldFrame();
    ModLuaSaveFrame(bSceneLoaded);
    g_ModLua.fSceneElapsed += fDt;
    if (g_ModLua.fShakeTimer > 0.0f)
        g_ModLua.fShakeTimer = SDL_max(0.0f, g_ModLua.fShakeTimer - fDt);
    if (g_ModLua.fDialogTimer > 0.0f)
        g_ModLua.fDialogTimer = SDL_max(0.0f, g_ModLua.fDialogTimer - fDt);

    // Update weather particles.
    if (g_ModLua.lWeatherType) {
        for (int32 i = 0; i < MOD_LUA_WEATHER_PARTICLES; i++) {
            SWeatherParticle &P = g_ModLua.aParticles[i];
            float fRate = g_ModLua.lWeatherType == 1 ? 1.85f : (g_ModLua.lWeatherType == 2 ? 0.28f : 0.14f);
            P.y += P.speed * fRate * fDt;
            P.x += P.drift * fDt;
            if (P.y > 1.05f)
                P.y -= 1.1f;
            if (P.x < -0.05f)
                P.x += 1.1f;
            if (P.x > 1.05f)
                P.x -= 1.1f;
        }
    }

    // Update standalone solid prop AABB collision + Ghost recording + Context [E] Actions.
    ZHitman3 *pHitman = ModHitman();
    if (pHitman && !g_ModLua.bMissionReady && IsGameplayScene(szScene)) {
        if (!g_ModLua.bInventoryReady && pHitman->InitInventoryPtr() && pHitman->GetInventory()) {
            g_ModLua.bInventoryReady = true;
            lua_pushstring(g_ModLua.L, szScene);
            FireEvent("inventory_ready", 1);
        }
        if (g_ModLua.bInventoryReady && ++g_ModLua.lReadyFrames >= 2) {
            SMapIconSDL aIcons[256];
            const int32 lCount = MapIconsGather(aIcons, 256);
            bool bPeople = false;
            for (int32 i = 0; i < lCount; i++)
                bPeople |= aIcons[i].lKind == MAP_ICON_PERSON;
            if (bPeople || g_ModLua.fSceneElapsed >= 4.0f) {
                g_ModLua.bMissionReady = true;
                g_ModLua.bReadyPeople = bPeople;
                lua_pushstring(g_ModLua.L, szScene);
                lua_pushboolean(g_ModLua.L, bPeople);
                FireEvent("mission_ready", 2);
            }
        }
    }
    ModLuaStepSystems(fDt, pHitman);
    ModLuaEventsFrame();
    ModLuaDynamicsFrame();
    ModLuaPropertiesFrame();
    ModLuaTasksFrame();
    ModLuaControlFrame(fDt);
    ModLuaDevFrame();
    lua_pushnumber(g_ModLua.L, fDt);
    FireEvent("frame", 1);
}
