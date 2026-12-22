#pragma once

// Pool records, included after the runtime limits and engine declarations.
// A Lua function the engine calls back, with the mod it belongs to. lRef is
// LUA_NOREF once the callback has been switched off.
struct SLuaCallback {
    uint64 lId;
    bool bScene;
    char szModId[64];
    int lRef;
    int32 lErrors;
    // Registered by a level's mission (or by a callback of one): removed when
    // the mission unloads (modluamission.cpp).
    bool bLevel;
};

struct SModDynamicLight {
    char szOwner[64];
    bool bActive;
    bool bSurface;
    bool bSpot;
    char szId[32];
    float vPos[3];
    float vDir[3];
    float vColor[3];
    float fRadius;
    float fIntensity;
    float fConeCos;
};

struct SModAiTag {
    bool bActive;
    REF rActor;
    bool bEnforcer;
    bool bAlly;
    float fSuspicion;
};

struct SModProjectile {
    bool bActive;
    char szId[32];
    char szGlb[128];
    char szModId[64];
    float vPos[3];
    float vVel[3];
    float fGravity;
    float fBounce;
    float fRadius;
    float fLife;
    uint32 lRgb;
    int lOnHitRef;
    bool bLevel;
    // Tells a slot's projectile from one spawned into it by its own on_hit.
    uint32 lSerial;
};

struct SModContextAction {
    bool bActive;
    char szId[48];
    char szLabel[96];
    char szModId[64];
    REF rGeom;
    float vPos[3];
    float fRadius;
    // How far from straight ahead of 47 it may be, as a cosine.
    float fFacing;
    bool bEnabled;
    int32 lPriority;
    int32 lMod;
    int32 lBinding;
    float fHold;
    float fHeld;
    bool bFired;
    SDL_Scancode Key;
    SLuaCallback Callback;
};

bool ModFindBinding(lua_State *L, int lArg, int32 *plMod, int32 *plBinding);
const char *ModActionButton(const SModContextAction &A, bool *pbPad);

struct SGhostFrame {
    float fTime;
    float x, y, z;
};

struct SModGhost {
    char szOwner[64];
    bool bActive;
    char szId[48];
    char szLabel[64];
    uint32 lRgb;
    float vPos[3];
    float vPrevPos[3];
    float fYaw;
    float fStride;
    bool bHoldingGun;
    float fPlayTime;
    bool bLoop;
    bool bPlayback;
    SGhostFrame *pFrames;
    int32 lFrameCount;
};

struct SModPatrol {
    bool bActive;
    REF rActor;
    float avPoints[MOD_LUA_MAX_PATROL_PTS][3];
    float afWait[MOD_LUA_MAX_PATROL_PTS];
    int32 lPointCount;
    int32 lCurrent;
    float fWaitTimer;
    float fSpeed;
};

struct SWeatherParticle {
    float x;
    float y;
    float speed;
    float drift;
    float len;
};

struct SLuaHudImage {
    char szOwner[64];
    char szKey[192];
    SDL_GPUTexture *pTexture;
    int32 lWidth;
    int32 lHeight;
    // obm.hud.snapshot: the part of the game picture to copy (0 to 1 of its
    // width and height), taken at the start of the next frame.
    bool bSnapshot;
    bool bSnapPending;
    bool bSnapLevels;
    float afSnapRect[4];
    int32 lSnapMaxWidth;
    int32 lSnapMaxHeight;
};

struct SDifficultyOverride {
    bool bActive;
    bool bHas[36];
    sDifficultySettings Values;
};

struct SLuaListener {
    char szEvent[96];
    int32 lPriority;
    bool bOnce;
    int32 lNext;
    SLuaCallback Callback;
};

struct SLuaMessageHook {
    char szMsgName[64];
    // The message's id, resolved from the name when the table that has it is
    // installed: GetZMsgName knows no names of script messages (ids from 1024).
    ZMSG lMsgId;
    SLuaCallback Callback;
};

struct SLuaApiHook {
    const ScriptInterface *pInterface;
    char szScriptFilter[64];
    SLuaCallback Callback;
};

struct SLuaScriptReplacement {
    char szScriptName[96];
    SLuaCallback Table;
};

// A tab of the debug overlay (F1) a mod draws with obm.ui (obm.debug.add_tab).
struct SLuaDebugTab {
    char szTitle[48];
    SLuaCallback Callback;
};

// Timing of nested calls: the mod and caller each level charges.
struct SLuaProfileLevel {
    int32 lMod;
    int32 lContext;
};

struct SLuaApiString {
    char *pszText;
};

struct SLuaDisabledScript {
    SLuaCallback Callback;
    char szScriptName[96];
    REF rObject;
};

struct SLuaCoroutineInstance {
    ZScriptC *pScript;
    REF rGeom;
    char szScriptName[96];
    char szModId[64];
    int lThreadRef;
    int lSelfRef;
    int lDefRef;
    float fWakeTime;
    bool bFinished;
    bool bLevel;
};

struct SLuaSceneScriptRecord {
    ZScriptC *pScript;
    REF rGeom;
    char szScriptName[96];
};

// The mission of the custom level being played: a Lua file named by the
// level's "mission" in mod.json, run in an environment of its own (whose
// globals fall back to the mod's) while the level's scene is loaded.
struct SLuaLevelMission {
    bool bLoaded;
    // The scene's scripts unloaded (a restart): the next load starts afresh.
    bool bScriptsUnloaded;
    // An unload asked for while Lua code was running.
    bool bUnloadPending;
    // The frame loop has fired scene_loaded for the mission's scene.
    bool bSceneSeen;
    char szLevelId[64];
    char szModId[64];
    char szScene[128];
    char szFile[160];
    int lEnvRef;
};
