#pragma once

// A context has a stable slot for the lifetime of the VM, even across a
// single-package reload. Pools refer to its identity, never to a Lua address.
#include "openblood/engine_types.h"
struct SGhostFrame;

constexpr int MOD_LUA_PROFILE_FRAMES = 120;
constexpr int MOD_LUA_PROFILE_CONTEXTS = 48;
// Outside the manifest ID grammar, so a package called "console" works too.
constexpr char MOD_LUA_CONSOLE_ID[] = "@console";

// Time spent in one named caller of a mod (an event, a hook), for the debug
// overlay's breakdown.
struct SLuaProfileContext {
    char szName[80];
    uint64 allocated, freed, calls, ticks;
    uint64 lFrameTicks;
    float fAverageMs;
};

// One mod's Lua side: its global environment, its require() cache and what
// it costs (the debug overlay's Mods tab).
struct ModContext {
    char szId[64];
    bool bFailed;
    bool bUiVisible;
    bool bPause;
    bool bReloadRequested;
    char szLastError[384];
    float fTimeScaleCap;
    int lEnvRef;
    int lModulesRef;
    int lFeaturesRef;
    int lExportsRef;
    int lSourcesRef;
    uint64 lSourceHash;
    bool bSourcesPrimed;
    int lResetRef;
    int lInteractionsRef; // ends every interaction and forgets the definitions
    bool bRecordingGhost;
    SGhostFrame *pRecFrames;
    int32 lRecCount;
    float fRecTimer;
    float fRecAccum;
    // This frame so far: performance-counter ticks spent in the mod's own Lua
    // (nested calls into other mods excluded) and calls from the engine.
    uint64 lFrameTicks;
    int32 lFrameCalls;
    float afHistoryMs[MOD_LUA_PROFILE_FRAMES];
    int32 alHistoryCalls[MOD_LUA_PROFILE_FRAMES];
    SLuaProfileContext aContexts[MOD_LUA_PROFILE_CONTEXTS];
    int32 lContextCount;
    int32 lErrors;
    // What the mod asks of game time and of the look input
    // (obm.time.set_scale, obm.input.set_look_scale): every mod's factor
    // multiplies the others'. bTimeScalePitch: the audio pitch follows its
    // time scale.
    float fTimeScale;
    bool bTimeScalePitch;
    float fLookScale;
};
