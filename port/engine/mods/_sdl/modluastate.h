#include "engine/mods/_sdl/lua/bindings.h"
#ifndef OPENBLOOD_PORT_ENGINE_MODS__SDL_MODLUASTATE_H
#define OPENBLOOD_PORT_ENGINE_MODS__SDL_MODLUASTATE_H

// Shared engine-facing state. The VM, environments, registrations and bindings
// have separate implementations. Per-mod lifetime data lives in modluacontext.h.

#include "engine/mods/_sdl/modlua.h"
#include "engine/mods/_sdl/modanimations.h"
#include "engine/mods/_sdl/modluacontext.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/mods/_sdl/modjson.h"
#include "engine/mods/_sdl/modglb.h"
#include "engine/mods/_sdl/modnet.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/audio/soundengine/_sdl/soundsdl.h"
#include "engine/debug/_sdl/debugui.h"
#include "engine/drawing/_ps2/zprimcontrolps2.h"
#include "engine/drawing/old/_sdl/meshsdl.h"
#include "engine/drawing/old/_sdl/skinmeshsdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/drawing/old/_sdl/highlightsdl.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/geombuffer.h"
#include "engine/zstdlib/_sdl/scriptcallsdl.h"
#include "openblood/scriptlevel.h"
#include "engine/system/_sdl/portoverride.h"
#include "hitman3/levelcontrol/_sdl/levelcontrolportsdl.h"
#include "hitman3/gui/_sdl/osdportsdl.h"
#include "engine/enginedata/scene.h"
#include "engine/eventsbase/coli.h"
#include "engine/eventsbase/scriptc.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/geomsbase/zroom.h"
#include "engine/geomsextend/zitem.h"
#include "engine/system/sysinterface.h"
#include "engine/zstdlib/zscriptc.h"
#include "hitman3/background/doors.h"
#include "hitman3/background/securitycamera.h"
#include "hitman3/camera/hm3camera.h"
#include "hitman3/characters/hm3actor.h"
#include "hitman3/characters/hm3items.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/gui/ingamemap.h"
#include "hitman3/gui/osd.h"
#include "hitman3/gui/_sdl/hudstylesdl.h"
#include "hitman3/gui/_sdl/mapiconssdl.h"
#include "hitman3/gui/interestlevel.h"
#include "engine/drawing/old/zdrawbuffer.h"
#include "engine/system/_sdl/settingssdl.h"
#include "hitman3/hitman3/hm3difficultysettings.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "hitman3/levelcontrol/rating.h"
#include "imgui.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>
#include <float.h>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

class ZActionMenuBase;
class ZSoundObject;

extern ZEngineDataBase *g_pEngineData;
extern ZGameData *g_pGameData;
extern ZSysInterface *g_pSysInterface;

enum {
    MOD_LUA_MAX_TASKS = 128,
    MOD_LUA_MAX_TASKS_PER_MOD = 32
};

enum {
    MOD_LUA_MAX_MODS = MOD_MAX_COUNT + 1, // the mods plus the F12 console
    MOD_LUA_MAX_LISTENERS = 256,
    // The first character of an interceptor's listener name (obm.intercept).
    MOD_LUA_INTERCEPT_PREFIX = '?',
    MOD_LUA_MAX_MSG_HOOKS = 64,
    MOD_LUA_MAX_API_HOOKS = 64,
    MOD_LUA_MAX_REPLACED_SCRIPTS = 64,
    MOD_LUA_MAX_DISABLED_SCRIPTS = 64,
    MOD_LUA_MAX_COROUTINES = 128,
    MOD_LUA_MAX_SCENE_SCRIPTS = 1024,
    MOD_LUA_MAX_HUD_IMAGES = 32,
    MOD_LUA_MAX_ACTIONS = 32,
    MOD_LUA_MAX_GHOSTS = 16,
    MOD_LUA_MAX_GHOST_FRAMES = 3600,
    MOD_LUA_MAX_PATROLS = 32,
    MOD_LUA_MAX_PATROL_PTS = 12,
    MOD_LUA_WEATHER_PARTICLES = 180,
    MOD_LUA_MAX_AI_TAGS = 64,
    MOD_LUA_MAX_PROJECTILES = 32,
    MOD_LUA_CONSOLE_LINES = 32,
    // Each call from the engine into Lua may run this many VM instructions,
    // counting everything it calls (docs/modding/README.md, "Limits").
    MOD_LUA_INSTRUCTION_LIMIT = 500000,
    // The count hook fires every MOD_LUA_HOOK_STEP instructions.
    MOD_LUA_HOOK_STEP = 1000,
    // A callback that raises this many errors is switched off until reload.
    MOD_LUA_MAX_CALLBACK_ERRORS = 5,
    // Copies of strings passed to obm.api; freed with the scene's scripts.
    MOD_LUA_MAX_API_STRINGS = 256,
    // Windows, popups and disabled blocks obm.ui may have begun at once.
    MOD_LUA_UI_SCOPE_DEPTH = 32,
    // Debug overlay tabs mods add (obm.debug.add_tab).
    MOD_LUA_MAX_DEBUG_TABS = 16,
    MOD_LUA_PROFILE_DEPTH = 32,
    // The heap owner of allocations made outside any mod's code.
    MOD_LUA_HEAP_RUNTIME = MOD_LUA_MAX_MODS
};

// The Lua heap of all mods together.
const size_t MOD_LUA_HEAP_LIMIT = 256u * 1024u * 1024u;

#include "engine/mods/_sdl/modluarecords.h"

struct SModLuaState {
    lua_State *L;
    bool bInitialized;
    int lSharedRef;
    bool bStagedPause;
    bool bProfileSources;
    bool bWatchFiles;
    uint64 lNextFilePoll;
    bool bInHudDraw;
    bool bCustomMissionRules;
    bool bSceneLoadedFired;
    char szLastScene[128];
    // The mod whose Lua code is running (set by ProtectedCall).
    char szCurrentModId[64];
    ModContext aMods[MOD_LUA_MAX_MODS];
    int32 lModCount;
    // The record of the mod whose code runs, or -1.
    int32 lCurrentMod;
    // Live Lua heap bytes by owner (a mod record, or MOD_LUA_HEAP_RUNTIME).
    size_t alHeapByMod[MOD_LUA_MAX_MODS + 1];
    // Exclusive timing of nested calls, and the history ring's next slot.
    SLuaProfileLevel aProfileStack[MOD_LUA_PROFILE_DEPTH];
    int32 lProfileDepth;
    uint64 lProfileStart;
    int32 lProfileFrame;
    // Ticks spent in all mods' Lua (for the runtime's own share) and in the
    // runtime's C++ around it.
    uint64 lLuaTicksTotal;
    uint64 lRuntimeFrameTicks;
    float afRuntimeHistoryMs[MOD_LUA_PROFILE_FRAMES];
    // The instruction budget of the call from the engine that is running.
    int32 lCallDepth;
    int32 lBudget;
    bool bBudgetExceeded;
    size_t lHeapBytes;
    // What obm.ui has begun in the running callback and not ended, innermost
    // last (EModUiScope); ModUiScopeUnwind ends what a callback left open.
    uint8 aUiScopes[MOD_LUA_UI_SCOPE_DEPTH];
    int32 lUiScopeDepth;
    SLuaApiString aApiStrings[MOD_LUA_MAX_API_STRINGS];
    int32 lApiStringCount;
    char szWarning[256];
    uint64 lNextRegistration;
    bool bSweepPending;
    uint32 lDroppedEvents;
    // Hash chains are one-based so zero-initialization gives empty buckets.
    int32 aEventHeads[128];
    SLuaListener aListeners[MOD_LUA_MAX_LISTENERS];
    int32 lListenerCount;
    SLuaMessageHook aMsgHooks[MOD_LUA_MAX_MSG_HOOKS];
    int32 lMsgHookCount;
    SLuaApiHook aApiHooks[MOD_LUA_MAX_API_HOOKS];
    int32 lApiHookCount;
    SLuaScriptReplacement aReplacements[MOD_LUA_MAX_REPLACED_SCRIPTS];
    int32 lReplacementCount;
    SLuaDisabledScript aDisabled[MOD_LUA_MAX_DISABLED_SCRIPTS];
    int32 lDisabledCount;
    SLuaCoroutineInstance aCoroutines[MOD_LUA_MAX_COROUTINES];
    int32 lCoroutineCount;
    // True while a level mission's code runs: what it registers is removed
    // with the mission.
    bool bLevelScope;
    SLuaLevelMission LevelMission;
    SHudPicture HudPicture;
    ImDrawList *pHudDrawList;
    // Clip rectangles obm.hud.push_clip left pushed on pHudDrawList.
    int32 lHudClipDepth;
    bool abHudHidden[MOD_HUD_COUNT];
    SDL_GPUTexture *weaponIconTexture;
    SDL_FRect weaponIconUV;
    SLuaHudImage aHudImages[MOD_LUA_MAX_HUD_IMAGES];
    int32 lHudImageCount;
    SDifficultyOverride Difficulty;
    SModAtmosphere Atmosphere;
    SModShaderConfig Shader;
    SModShaderConfig Passes[MOD_POST_PASSES];
    float fTimeScale;
    float fFovScale;
    float fShakeIntensity;
    float fShakeTimer;
    bool bLightTint;
    float afLightTint[3];
    bool bBlackout;
    bool bFlashlight;
    float fFlashlightIntensity;
    int32 lWeatherType; // 0=none, 1=rain, 2=snow, 3=ash
    float fWeatherIntensity;
    bool bWeatherInit;
    SWeatherParticle aParticles[MOD_LUA_WEATHER_PARTICLES];
    SModContextAction aActions[MOD_LUA_MAX_ACTIONS];
    int32 lNearestAction;
    SModGhost aGhosts[MOD_LUA_MAX_GHOSTS];
    SModPatrol aPatrols[MOD_LUA_MAX_PATROLS];
    bool bUiVisible;
    bool bInUiDraw;
    // A mesh cache clear asked for while the frame was being drawn
    // (ModLuaModelsChanged), done at the next frame start.
    bool bMeshCachePending;
    SLuaDebugTab aDebugTabs[MOD_LUA_MAX_DEBUG_TABS];
    int32 lDebugTabCount;
    // The mods' bindings this frame, by ModManager index (obm.input.binding_*).
    bool aabBindingDown[MOD_MAX_COUNT][MOD_MAX_BINDINGS];
    bool aabBindingPressed[MOD_MAX_COUNT][MOD_MAX_BINDINGS];
    bool aabBindingReleased[MOD_MAX_COUNT][MOD_MAX_BINDINGS];
    // The gamepad's buttons this frame (obm.input.pad_down, pad_pressed).
    bool abPadDown[SDL_GAMEPAD_BUTTON_COUNT];
    bool abPadPressed[SDL_GAMEPAD_BUTTON_COUNT];
    // The product of the mods' time scales whose pitch follows them, and of
    // their look scales.
    float fPitchTimeScale;
    float fLookScale;
    // obm.time.pause: the mods hold the game paused, and whether it was before.
    bool bPausedByMods;
    bool bPauseWasPaused;
    // obm.camera.set_override with move_camera: the game's main camera itself
    // goes to the override, so rooms and visibility follow it.
    bool bCamRenderOnly;
    bool bCamOvMove;
    // obm.movies: skip_intros (-1 as the launcher says), and a skip asked for
    // during movie_start.
    int32 lSkipIntros;
    bool bInMovieStart;
    bool bSkipMovie;
    bool bInventoryReady;
    bool bMissionReady;
    bool bReadyPeople;
    bool bReloading;
    int32 lReadyFrames;
    float fSceneElapsed;
    bool abPrevKeys[SDL_SCANCODE_COUNT];
    bool abJustPressed[SDL_SCANCODE_COUNT];
    // The last main camera pose and the camera override
    bool bHasCamPose;
    float vCamPos[3];
    float mCamMat[9];
    bool bCamOverride;
    float vCamOvPos[3];
    float vCamOvTarget[3];
    float fCamOvFovScale;
    float fCamOvHorizontalFov;
    // Point and spot lights
    SModDynamicLight aDynLights[MOD_LUA_MAX_DYN_LIGHTS];
    // AI tags: enforcers, allies, suspicion
    SModAiTag aAiTags[MOD_LUA_MAX_AI_TAGS];
    // Projectiles
    SModProjectile aProjectiles[MOD_LUA_MAX_PROJECTILES];
    uint32 lProjectileSerial;
    // The F12 console, its Lua prompt and the contract creator draft
    bool bConsoleOpen;
    bool bPendingHotReload;
    bool bAutoSlowMoPitch;
    char szReplInput[256];
    char aszConsoleLog[MOD_LUA_CONSOLE_LINES][256];
    int32 lConsoleLogCount;
    char szContractDraftTitle[64];
    char aszContractDraftTargets[MOD_CONTRACT_MAX_TARGETS][96];
    int32 lContractDraftTargets;
    bool bContractDraftSuitOnly;
};

// The scene's scripts as they loaded. They belong to the engine, not to the
// Lua state, so they survive a hot reload; PortModScriptsUnloaded clears them.
struct SLuaSceneScripts {
    SLuaSceneScriptRecord aScripts[MOD_LUA_MAX_SCENE_SCRIPTS];
    int32 lCount;
};

extern SModLuaState g_ModLua;
extern SLuaSceneScripts g_ModLuaSceneScripts;
extern SDL_GPUDevice *g_pModLuaGpuDevice;

void ModLuaAddNamespace(lua_State *L, const char *pszName, const luaL_Reg *pFunctions);
void ModLuaRegisterWorld(lua_State *L);
void ModLuaRegisterCamera(lua_State *L);
void ModLuaRegisterAudio(lua_State *L);
void ModLuaRegisterPresentation(lua_State *L);
void ModLuaRegisterHud(lua_State *L);
void ModLuaRegisterLevel(lua_State *L);
void ModLuaRegisterGameplay(lua_State *L);
void ModLuaRegisterScripts(lua_State *L);
// modluagame.cpp: bindings, pad and mouse input, pausing, the debug overlay's
// tabs, cheats, quick saves, movies, highlights and the rest of the API the
// built-in mods need.
void ModLuaRegisterGame(lua_State *L);
// obm.world and obm.player items, outfits and weapons (modluaequipment.cpp).
void ModLuaRegisterEquipment(lua_State *L);
ImFont *ModLuaFont(lua_Integer id);
void ModLuaReleaseFonts(const char *owner);
void ModLuaSwapFonts(const char *owner);
void ModLuaRegisterVisual(lua_State *L);
void ModLuaRegisterDebugger(lua_State *L);
void ModLuaDebugPanel();
bool ModLuaLineEnabled();
void ModLuaCollectStack(lua_State *L);
void ModLuaFlamePanel();
void ModLuaDebugLine(lua_State *L, lua_Debug *frame);
void ModLuaWatchLines(lua_State *L);
void ModLuaDebugForget(lua_State *L);
bool ModLuaBreakTask(lua_State *L, bool pause);
void ModLuaRegisterDynamics(lua_State *L);
void ModLuaDynamicsFrame();
void ModLuaDynamicsReset();
int ModLuaObserve(lua_State *L);
void ModLuaPropertiesReset();
void ModLuaPropertiesFrame();
void ModLuaRegisterObject(lua_State *L);
void ModLuaRegisterNav(lua_State *L);
const char *ModItemClassName(EHM3ItemType eType);
const char *ModOutfitName(REF rHmAs);
void ModPushItemIdentity(lua_State *L, ZGEOM *pItem);
void ModPushKillInfo(lua_State *L, ZHM3Actor *pActor);
void ModLuaEquipmentFrameBegin();
void ModLuaEquipmentReset();
// modluaactors.cpp: facing, animations and patrols that use the pathfinder;
// modluamusic.cpp: obm.music and sound emitters that follow objects;
// modluamap.cpp: the pause map's mod icons and labels (obm.map);
// modluaobjectives.cpp: objectives mods add (obm.mission.add_objective).
// Registered from ModLuaRegisterEquipment; their frames run from
// ModLuaControlFrame and they reset with ModLuaGameReset.
void ModLuaRegisterActors(lua_State *L);
void ModLuaRegisterMusic(lua_State *L);
void ModLuaRegisterMap(lua_State *L);
void ModLuaReleaseObstacles(const char *owner, bool swap);
void ModLuaRegisterObjectives(lua_State *L);
void ModLuaObjectivesReset();
void ModLuaReleaseLocks(const char *id, bool swap);
void ModLuaReleaseObjectives(const char *id, bool swap);
void ModLuaActorsFrame(float fDt);
void ModLuaActorsReset();
void ModLuaMusicFrame();
void ModLuaMusicReset();
void ModLuaMapReset();
// Turns 47 or a person to face fDegrees (0 faces +Z, 90 faces +X); false for
// other objects.
bool ModSetGeomYaw(ZGEOM *pGeom, float fDegrees);
// obm.ai.play_anim's lock: the actor's own script does not update.
bool ModLuaActorLocked(REF rActor, bool anchoredOnly = false);
// obm.ai.set_patrol with pathfind: false when all patrol slots are taken.
bool ModLuaSetPathPatrol(REF rActor, const float (*avPoints)[3], const float *afWait, int32 lCount, bool bRun);
void ModLuaClearPathPatrol(REF rActor);
// Recomputes the time and look scales from every mod's factors.
void ModLuaUpdateScales();
void ModLuaUpdateVisibility();
void ModLuaReleasePause(ModContext &mod);
// Once a frame before the events: binding and pad edges, the frame's
// highlights cleared, the look scale applied.
void ModLuaGameFrameBegin();
// The scene went away / the runtime stops: pauses and overrides the mods held end.
void ModLuaGameReset();
void ModLuaGameShutdown();
// obm.mission.hold: once a frame after scene_loaded (locks 47, counts the
// timeout, runs the release fade), and how much of the black covers the game
// (0 to 1) under the mods' HUD.
void ModLuaHoldFrame();
float ModLuaHoldCover();
// modluamission.cpp: the level mission lifetime.
// Loads the active custom level's mission when its scene is the one loading
// (and unloads a mission whose scene has gone). bSceneLoaded: called as the
// frame loop fires scene_loaded, so the mission belongs to the loaded scene.
void ModLuaLevelMissionEnsure(bool bSceneLoaded);
void ModLuaLevelMissionUnload();
bool ModLuaStageMission(const SModInfo &info, SLuaLevelMission &mission);
void ModLuaPreviewMission(const SModLevelDef &level, int (*read)(lua_State *));
// The loaded scene went away (after scene_unload): its mission goes with it.
void ModLuaLevelMissionSceneUnloaded();
// The scene's script module unloaded.
void ModLuaLevelMissionScriptsUnloaded();
ModContext *ModLuaCreateModEnvironment(lua_State *L, const char *pszModId);

ZHM3GameData *HM3Game();
// 47 (0 before the level has him).
ZHitman3 *ModHitman();
// The mod of this id when it is active (loaded and switched on), else 0.
const SModInfo *ModLuaFindActiveMod(const char *pszModId);
// The record of the mod whose Lua code is running, or 0.
inline ModContext *ModLuaCallerRecord()
{
    return g_ModLua.lCurrentMod >= 0 && g_ModLua.lCurrentMod < g_ModLua.lModCount ? &g_ModLua.aMods[g_ModLua.lCurrentMod] : 0;
}
// The vanilla HUD element of this name (obm.hud's "health", "weapon" and so
// on, ignoring case: an EModHudElement), or -1.
int32 ModHudElementIndex(const char *pszName);
// Calls pfnVisit for each sound the level's music controller plays: its music
// (bMusic true), then the music its emitters play (its other sources and its
// 3D music). False, with no calls, outside a level.
bool ModVisitMusicSounds(void (*pfnVisit)(ZSoundObject *pSound, bool bMusic, void *pContext), void *pContext);
// An action or pickup menu's entries in the order the player meets them, from
// the focused one (the first while the menu is closed): how many there are (0
// for a missing or disabled menu), and the object of the nth, which is 0 for
// Cancel, an entry without one and 47 himself.
uint32 ModActionMenuCount(ZActionMenuBase *pMenu);
ZGEOM *ModActionMenuObject(ZActionMenuBase *pMenu, uint32 n);
void SceneBaseName(const char *pszScene, char *pszOut, size_t lSize);
void LuaCallBegin();
void LuaCallEnd();
void ReportLuaError(const char *pszModId, const char *pszContext, const char *pszMsg);
bool ProtectedCall(lua_State *L, int nArgs, int nResults, const char *pszModId, const char *pszContext);
bool ProtectedCallError(lua_State *L, int nArgs, int nResults, const char *pszModId, const char *pszContext, char *pszError, size_t lErrorSize);
bool PushCallback(lua_State *L, const SLuaCallback &Callback);
void StoreCallback(lua_State *L, int lIndex, SLuaCallback *pCallback);
void ReleaseCallback(lua_State *L, SLuaCallback *pCallback);
bool CallCallback(lua_State *L, SLuaCallback *pCallback, int nArgs, int nResults, const char *pszContext);
ZBaseGeom *ModRefToBaseGeom(lua_Integer lRef);
ZGEOM *ModRefToGeom(lua_Integer lRef);
ZGEOM *CheckGeomArg(lua_State *L, int lArg);
inline bool ModIsFinite(double fValue)
{
    return !SDL_isnan(fValue) && !SDL_isinf(fValue);
}
// The number at pszKey of the table at lIndex, when it is one (a numeric string
// too, as lua_isnumber says): false, leaving *pOut alone, otherwise.
inline bool ModReadNumberField(lua_State *L, int lIndex, const char *pszKey, lua_Number *pOut)
{
    lua_getfield(L, lIndex, pszKey);
    const bool bOk = lua_isnumber(L, -1) != 0;
    if (bOk)
        *pOut = lua_tonumber(L, -1);
    lua_pop(L, 1);
    return bOk;
}
inline bool ModReadFloatField(lua_State *L, int lIndex, const char *pszKey, float *pfOut)
{
    lua_Number fValue = 0.0;
    const bool bOk = ModReadNumberField(L, lIndex, pszKey, &fValue);
    if (bOk) {
        if (!ModIsFinite(fValue) || SDL_fabs(fValue) > FLT_MAX)
            luaL_error(L, "expected a finite number in %s", pszKey);
        *pfOut = static_cast<float>(fValue);
    }
    return bOk;
}
// luaL_checknumber and luaL_optnumber for values the engine keeps (scales,
// places, colours): NaN and infinities raise an argument error.
lua_Number ModCheckFinite(lua_State *L, int lArg);
lua_Number ModOptFinite(lua_State *L, int lArg, lua_Number fDefault);
void PushJsonToLua(lua_State *L, const SModJson *pJson);
SModJson *ModLuaDescribeJson(lua_State *L, int lIndex);
SModJson *ModLuaToJson(lua_State *L, int lIndex, bool *pbTooLarge);
void ModLuaRegisterTask(lua_State *L);
void ModLuaTasksBeginFrame(float fDt);
void ModLuaTasksFrame();
void ModLuaTasksClear();
void ModLuaTasksClearLevel();
bool ModLuaMenuPauseMenuOpen();
bool ModLuaDevFreeCamHoldsPause();
void ModLuaRegisterText(lua_State *L);
void ModLuaRegisterSave(lua_State *L);
void ModLuaSaveFrame(bool bSceneLoaded);
void ModLuaRegisterDev(lua_State *L);
void ModLuaRegisterPlatform(lua_State *L);
struct SLuaUsage {
    int listeners, messages, hooks, tasks, lights, actions, ghosts, projectiles, props;
};
SLuaUsage ModLuaUsage(const char *owner);
void ModLuaTaskDetails(const char *owner);
void ModLuaRegisterStorage(lua_State *L, bool launcher);
void ModLuaBindStorage(lua_State *L, const char *pszModId);
void BuildTemplateEnvironment(lua_State *L);
void ModLuaProfileEndFrame();
lua_State *ModLuaNewState();
bool CallScoped(lua_State *L, int nArgs, int nResults, const char *pszModId, const char *pszContext, bool bLevel);
int LuaObmOn(lua_State *L);
int LuaObmOnce(lua_State *L);
int LuaObmOff(lua_State *L);
int LuaObmIntercept(lua_State *L);
int LuaObmUnintercept(lua_State *L);
void ModLuaRegisterMenu(lua_State *L);
void ModLuaMenuFrame();
void ModLuaMenuSceneUnload();
void ModLuaMenuNoteOutcome(bool bFailed, const char *pszReason);
void ModLuaDevShutdown();
void ModLuaRegisterControl(lua_State *L);
void ModLuaControlFrame(float fDt);
void ModLuaControlReset();
const char *ActionTypeName(int32 eType);
void PromptText(const char *pszRaw, char *pszOut, size_t lOutSize);
void ModLuaDevFrame();
// obm.dev.view, in modluaview.cpp.
void ModLuaRegisterView(lua_State *L);
bool ModLuaViewShown();
void ModLuaViewFrame();
void ModLuaViewLabels(ImDrawList *pList, const SHudPicture &Picture);
const char *ModActorBehaviour(ZHM3Actor *pActor);
const char *ActorDisplayName(const ZHM3Actor *pActor);
void ModLuaDevSceneUnload();
ModContext *FindModRecord(const char *pszModId);
bool LoadModChunk(lua_State *L, const char *pBuffer, size_t lSize, const char *pszChunkName, int lEnvIndex);
int LuaDevModSave(lua_State *L);
void FireEvent(const char *pszEvent, int nArgs, const char *owner = nullptr, lua_State *thread = nullptr);
int ModLuaSubscription(lua_State *L, const SLuaCallback &callback);
bool ModLuaHasListeners(const char *event);
void ModLuaIndexListeners();
void ModLuaSweep(const char *owner = nullptr, bool scene = false, bool level = false);
void ModLuaRegisterEvents(lua_State *L);
const char *ModLuaCheckEvent(lua_State *L, int index);
void ModLuaCopyArg(lua_State *L, int index);
void ModLuaWakeEvent(lua_State *L, const char *name, int first, int count, const char *owner);
bool ModLuaTaskWaiting(const char *name);
void ModLuaClearOwner(const char *owner);
void ModLuaResetLibrary(ModContext &mod, bool closing);
void ModLuaResetLibraries(bool closing);
void ModLuaInitializeEntries();
void ModLuaRegisterWidgets(lua_State *L);
void ModLuaRegisterUi(lua_State *L);
void ModLuaRegisterDoors(lua_State *L);
void ModLuaStepSystems(float fDt, ZHitman3 *pHitman);
void ModLuaRegisterServices(lua_State *L);
void ModLuaSwapMap(const char *id);
void ModLuaRemoveMap(const char *owner);
void ModLuaSwapTasks(const char *owner);
void ModLuaSwapDevTasks(const char *owner);
void ModLuaSwapBindings(const char *owner);
void ModLuaSwapModels(const char *owner);
void ModLuaSwapSockets(const char *owner);
void ModLuaValidateData(lua_State *L, int index);
void ModLuaWatchFiles();
void ModLuaClearDevTasks(const char *owner);
int ModLuaTaskCount(const char *owner);
void ModLuaClearTasks(const char *owner);
void ModLuaReloadPending();
void ModLuaClearCoroutines(const char *owner, bool level);
// obm.intercept: whether any mod intercepts `pszName` in a loaded scene, and
// the call of each interceptor with the nArgs values on the stack. pfnResult
// sees each one's result at the top, with the arguments from lFirstArg below
// it (it may replace them for the next interceptor), and returns false to stop
// there. The arguments are popped.
bool ModInterceptActive(const char *pszName);
void FireIntercept(const char *pszName, int nArgs, bool (*pfnResult)(lua_State *L, int lFirstArg, void *pUser), void *pUser);
void ClearCoroutines();
void MoveGeomWorldPos(ZGEOM *pGeom, const float vPos[3]);
bool PerformWorldRaycast(const float vStart[3], const float vEnd[3],
    float vOutHit[3], float vOutNorm[3], float *pfOutDist,
    REF *prOutGeom, char *pszOutName, size_t lNameSize, bool *pbOutActor, uint32 *plOutSurface = 0);
SModAiTag *FindOrAllocAiTag(REF rActor, bool bCreate);
CDoorBase *FindDoorEvent(ZGEOM *pG);
void PushDoor(lua_State *L, ZGEOM *pG, CDoorBase *pDoor);
void PushActorTable(lua_State *L, ZHM3Actor *pActor);
void PushOutfit(lua_State *L, ZHM3HmAs *pOutfit, ZHitman3 *pHitman);
// A room table, as obm.world.rooms() lists them (modluanav.cpp).
struct SModWorldZone;
void PushRoom(lua_State *L, ZROOM *pRoom, const SModWorldZone *pZone = 0);
const char *SuspicionLevelName(int lLevel);
void ModLuaEventsFrame();
void ModLuaEventsReset();
// What a person last noticed, in modluanotice.cpp: the game's perception
// message (its type, reason and interest level).
struct SModNotice {
    REF rPerson;
    REF rSource;
    int32 lType;
    int32 lInfo;
    int32 lLevel;
    float fDistance;
    float fTime;
    float vPos[3];
};
const SModNotice *ModNoticeOf(REF rPerson);
const char *ModNoticeReason(const SModNotice &Notice);
const char *ModNoticeLevel(const SModNotice &Notice);
float ModNoticeAge(const SModNotice &Notice);
void ModPushNotice(lua_State *L, const SModNotice &Notice);
void ModNoticesReset();
void ModLuaQueueNotice(const SModNotice &Notice);
void ModLuaInterceptReset();
int LuaAiSetInvulnerable(lua_State *L);
int LuaAiIsInvulnerable(lua_State *L);
ZSecurityCamera *FindCameraEvent(ZGEOM *pG);
int LuaMissionShowInfo(lua_State *L);
int LuaMissionShowWarning(lua_State *L);
void PortModHudShutdownGpu();
// Takes the pending obm.hud.snapshot copies from the last frame's picture;
// called at the start of the frame, between frames.
void ModLuaHudSnapshotsFrame();
bool ModLuaCameraAxes(float *pForward, float *pRight);
int32 ModLuaFindModIndex(const char *pszModId);
void ModLuaProfileEnter(int32 lMod, const char *pszContext);
void ModLuaProfileLeave();
// Times the runtime's own C++ in a scope, minus the Lua it calls.
struct SModLuaRuntimeTimer {
    uint64 lStart;
    uint64 lLuaBefore;
    SModLuaRuntimeTimer();
    ~SModLuaRuntimeTimer();
};
void ClearProjectiles(lua_State *L, const char *owner = nullptr);
const char *ModLuaResourceId(lua_State *L, int index, size_t capacity);
const char *ModLuaOwnerArg(lua_State *L);
void ModLuaClearGhosts(const char *owner);
void ModLuaClearLights(const char *owner);
// The model replacements changed: drop the built meshes (now, or at the next
// frame start when called while the frame is drawn).
void ModLuaModelsChanged();
// The prop a projectile with a .glb is drawn as, named by its slot: the
// projectile's own id ("proj" by default) is not unique, and a prop of that
// name may be a mod's own.
void ModProjectilePropId(int32 lSlot, char *pszOut, size_t lSize);
// obm.ui's open windows, popups and disabled blocks (modluapresentation.cpp).
enum EModUiScope {
    MOD_UI_WINDOW = 1,
    MOD_UI_POPUP = 2,
    MOD_UI_DISABLED = 3
};
// Records a scope about to begin; raises a Lua error when MOD_LUA_UI_SCOPE_DEPTH
// are open.
void ModUiScopeBegin(lua_State *L, EModUiScope eScope);
// The innermost open window or popup (disabled blocks skipped), or 0.
int32 ModUiScopeContainer();
// Ends the innermost window or popup if it is of this kind, with the disabled
// blocks begun inside it; false (nothing ended) otherwise.
bool ModUiScopeEnd(EModUiScope eScope);
// Ends the innermost disabled block if it is innermost of all.
bool ModUiScopeEndDisabled();
// Ends what is open above lDepth (everything for 0), innermost first.
void ModUiScopeUnwind(int32 lDepth = 0);
void ReleaseApiStrings();
void ConsoleAddLog(const char *pszFmt, ...);
void DrawBuiltinModConsole();

#endif
