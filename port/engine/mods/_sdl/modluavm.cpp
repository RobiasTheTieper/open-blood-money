#include "engine/mods/_sdl/modluastate.h"

// --- Watchdog, heap limit and protected calls ---
//
// Every call from the engine into Lua goes through ProtectedCall. The
// outermost one starts a budget of MOD_LUA_INSTRUCTION_LIMIT instructions
// that nested calls (an engine hook a mod triggers) share. Once the budget is
// spent the count hook fires on every instruction and raises each time, so a
// pcall in the mod cannot catch the error and carry on.

static void InstructionWatchdog(lua_State *L, lua_Debug *frame)
{
    if (frame->event == LUA_HOOKLINE) {
        ModLuaDebugLine(L, frame);
        return;
    }
    const int lCount = lua_gethookcount(L);
    if (lCount > 1)
        ModLuaCollectStack(L);
    if (!g_ModLua.bBudgetExceeded) {
        g_ModLua.lBudget -= lCount;
        if (g_ModLua.lBudget > 0) {
            // A coroutine left at a step of 1 by an earlier abort goes back
            // to the normal step.
            if (lCount != MOD_LUA_HOOK_STEP)
                lua_sethook(L, InstructionWatchdog, LUA_MASKCOUNT | (ModLuaLineEnabled() ? LUA_MASKLINE : 0), MOD_LUA_HOOK_STEP);
            return;
        }
        g_ModLua.bBudgetExceeded = true;
    }
    if (lCount != 1)
        lua_sethook(L, InstructionWatchdog, LUA_MASKCOUNT, 1);
    luaL_error(L, "instruction limit exceeded (%d instructions)", MOD_LUA_INSTRUCTION_LIMIT);
}

void ModLuaWatchLines(lua_State *L)
{
    int mask = LUA_MASKCOUNT | (ModLuaLineEnabled() ? LUA_MASKLINE : 0);
    if (lua_gethookmask(L) != mask && !g_ModLua.bBudgetExceeded)
        lua_sethook(L, InstructionWatchdog, mask, MOD_LUA_HOOK_STEP);
}

// Every Lua block starts with a header naming the mod whose code allocated
// it, so the debug overlay can show each mod's live heap. 16 bytes keep the
// block aligned as malloc aligns it.
enum {
    LUA_BLOCK_HEADER = 16
};

static int32 CurrentHeapOwner()
{
    return g_ModLua.lCurrentMod >= 0 ? g_ModLua.lCurrentMod : MOD_LUA_HEAP_RUNTIME;
}

static void ProfileMemory(size_t oldBytes, size_t newBytes)
{
    auto &s = g_ModLua;
    if (!s.lProfileDepth || s.lProfileDepth > MOD_LUA_PROFILE_DEPTH)
        return;
    auto &level = s.aProfileStack[s.lProfileDepth - 1];
    if (level.lMod < 0 || level.lContext < 0)
        return;
    auto &context = s.aMods[level.lMod].aContexts[level.lContext];
    if (newBytes >= oldBytes)
        context.allocated += newBytes - oldBytes;
    else
        context.freed += oldBytes - newBytes;
}

// Mods share one heap of MOD_LUA_HEAP_LIMIT bytes. Only growth inside a call
// from the engine can fail; the runtime's own pushes outside a call always
// succeed so they cannot raise an unprotected error.
static void *LuaAllocate(void *, void *pBlock, size_t, size_t lNewSize)
{
    char *pBase = pBlock ? static_cast<char *>(pBlock) - LUA_BLOCK_HEADER : 0;
    size_t lOld = 0;
    int32 lOwner = CurrentHeapOwner();
    if (pBase) {
        SDL_memcpy(&lOld, pBase, sizeof(lOld));
        SDL_memcpy(&lOwner, pBase + 8, sizeof(lOwner));
    }
    if (lNewSize == 0) {
        if (pBase) {
            ProfileMemory(lOld, 0);
            g_ModLua.lHeapBytes -= lOld;
            g_ModLua.alHeapByMod[lOwner] -= lOld;
            SDL_free(pBase);
        }
        return 0;
    }
    if (lNewSize > lOld && g_ModLua.lCallDepth > 0 && g_ModLua.lHeapBytes - lOld + lNewSize > MOD_LUA_HEAP_LIMIT)
        return 0;
    char *pNew = static_cast<char *>(SDL_realloc(pBase, lNewSize + LUA_BLOCK_HEADER));
    if (!pNew)
        return 0;
    ProfileMemory(lOld, lNewSize);
    g_ModLua.lHeapBytes = g_ModLua.lHeapBytes - lOld + lNewSize;
    g_ModLua.alHeapByMod[lOwner] = g_ModLua.alHeapByMod[lOwner] - lOld + lNewSize;
    SDL_memcpy(pNew, &lNewSize, sizeof(lNewSize));
    SDL_memcpy(pNew + 8, &lOwner, sizeof(lOwner));
    return pNew + LUA_BLOCK_HEADER;
}

// --- Per-mod timing (the debug overlay's Mods tab) ---
//
// Calls from the engine into Lua nest (an engine hook a mod triggers calls
// other mods), so time is charged exclusively: the running level is charged
// up to the moment a nested call starts and again from when it returns.

int32 ModLuaFindModIndex(const char *pszModId)
{
    if (!pszModId)
        return -1;
    for (int32 i = 0; i < g_ModLua.lModCount; i++) {
        if (SDL_strcmp(g_ModLua.aMods[i].szId, pszModId) == 0)
            return i;
    }
    return -1;
}

// The caller's slot in the mod's breakdown; callers past the table share the
// last slot.
static int32 ProfileContext(ModContext &Mod, const char *pszContext)
{
    if (!pszContext)
        pszContext = "call";
    for (int32 i = 0; i < Mod.lContextCount; i++) {
        if (SDL_strncmp(Mod.aContexts[i].szName, pszContext, sizeof(Mod.aContexts[i].szName) - 1) == 0)
            return i;
    }
    if (Mod.lContextCount == MOD_LUA_PROFILE_CONTEXTS) {
        SDL_strlcpy(Mod.aContexts[MOD_LUA_PROFILE_CONTEXTS - 1].szName, "other", sizeof(Mod.aContexts[0].szName));
        return MOD_LUA_PROFILE_CONTEXTS - 1;
    }
    SLuaProfileContext &Context = Mod.aContexts[Mod.lContextCount];
    SDL_zero(Context);
    SDL_strlcpy(Context.szName, pszContext, sizeof(Context.szName));
    return Mod.lContextCount++;
}

static void ProfileCharge(uint64 lNow)
{
    const int32 lLevel = SDL_min(g_ModLua.lProfileDepth, static_cast<int32>(MOD_LUA_PROFILE_DEPTH)) - 1;
    if (lLevel < 0)
        return;
    const uint64 lTicks = lNow - g_ModLua.lProfileStart;
    g_ModLua.lLuaTicksTotal += lTicks;
    const SLuaProfileLevel &Level = g_ModLua.aProfileStack[lLevel];
    if (Level.lMod < 0)
        return;
    ModContext &Mod = g_ModLua.aMods[Level.lMod];
    Mod.lFrameTicks += lTicks;
    if (Level.lContext >= 0) {
        Mod.aContexts[Level.lContext].lFrameTicks += lTicks;
        Mod.aContexts[Level.lContext].ticks += lTicks;
    }
}

void ModLuaProfileEnter(int32 lMod, const char *pszContext)
{
    const uint64 lNow = SDL_GetPerformanceCounter();
    ProfileCharge(lNow);
    if (g_ModLua.lProfileDepth < MOD_LUA_PROFILE_DEPTH) {
        SLuaProfileLevel &Level = g_ModLua.aProfileStack[g_ModLua.lProfileDepth];
        Level.lMod = lMod;
        Level.lContext = lMod >= 0 ? ProfileContext(g_ModLua.aMods[lMod], pszContext) : -1;
        if (Level.lContext >= 0)
            ++g_ModLua.aMods[lMod].aContexts[Level.lContext].calls;
    }
    g_ModLua.lProfileDepth++;
    if (lMod >= 0)
        g_ModLua.aMods[lMod].lFrameCalls++;
    g_ModLua.lProfileStart = lNow;
}

void ModLuaProfileLeave()
{
    const uint64 lNow = SDL_GetPerformanceCounter();
    ProfileCharge(lNow);
    if (g_ModLua.lProfileDepth > 0)
        g_ModLua.lProfileDepth--;
    if (!g_ModLua.lProfileDepth && ModLuaLineEnabled())
        ModLuaDebugForget(g_ModLua.L);
    g_ModLua.lProfileStart = lNow;
}

SModLuaRuntimeTimer::SModLuaRuntimeTimer() : lStart(SDL_GetPerformanceCounter()), lLuaBefore(g_ModLua.lLuaTicksTotal)
{
}

SModLuaRuntimeTimer::~SModLuaRuntimeTimer()
{
    const uint64 lElapsed = SDL_GetPerformanceCounter() - lStart;
    // A reload inside the scope resets the totals; that scope is not counted.
    if (g_ModLua.lLuaTicksTotal < lLuaBefore)
        return;
    const uint64 lLua = g_ModLua.lLuaTicksTotal - lLuaBefore;
    if (lElapsed > lLua)
        g_ModLua.lRuntimeFrameTicks += lElapsed - lLua;
}

static float TicksToMs(uint64 lTicks)
{
    return static_cast<float>(static_cast<double>(lTicks) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency()));
}

// Closes a frame of timings: each mod's time and calls go into the history
// ring, and each caller's time into its moving average.
void ModLuaProfileEndFrame()
{
    const int32 lSlot = g_ModLua.lProfileFrame;
    for (int32 i = 0; i < g_ModLua.lModCount; i++) {
        ModContext &Mod = g_ModLua.aMods[i];
        Mod.afHistoryMs[lSlot] = TicksToMs(Mod.lFrameTicks);
        Mod.alHistoryCalls[lSlot] = Mod.lFrameCalls;
        Mod.lFrameTicks = 0;
        Mod.lFrameCalls = 0;
        for (int32 c = 0; c < Mod.lContextCount; c++) {
            SLuaProfileContext &Context = Mod.aContexts[c];
            Context.fAverageMs = Context.fAverageMs * 0.95f + TicksToMs(Context.lFrameTicks) * 0.05f;
            Context.lFrameTicks = 0;
        }
    }
    g_ModLua.afRuntimeHistoryMs[lSlot] = TicksToMs(g_ModLua.lRuntimeFrameTicks);
    g_ModLua.lRuntimeFrameTicks = 0;
    g_ModLua.lProfileFrame = (lSlot + 1) % MOD_LUA_PROFILE_FRAMES;
}

static int LuaPanic(lua_State *L)
{
    const char *pszMsg = lua_tostring(L, -1);
    SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "mods: unprotected Lua error: %s", pszMsg ? pszMsg : "?");
    return 0;
}

// warn() from a mod, shown in the F12 console. Control messages ("@on") are
// ignored; warnings are always shown.
static void LuaWarning(void *, const char *pszMsg, int bContinued)
{
    const size_t lUsed = SDL_strlen(g_ModLua.szWarning);
    if (lUsed == 0 && !bContinued && pszMsg[0] == '@')
        return;
    SDL_strlcat(g_ModLua.szWarning, pszMsg, sizeof(g_ModLua.szWarning));
    if (bContinued)
        return;
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[mod:%s] warning: %s", g_ModLua.szCurrentModId, g_ModLua.szWarning);
    ConsoleAddLog("[%s] warning: %s", g_ModLua.szCurrentModId, g_ModLua.szWarning);
    g_ModLua.szWarning[0] = 0;
}

void LuaCallBegin()
{
    if (g_ModLua.lCallDepth++ == 0) {
        g_ModLua.lBudget = MOD_LUA_INSTRUCTION_LIMIT;
        g_ModLua.bBudgetExceeded = false;
    }
}

void LuaCallEnd()
{
    if (--g_ModLua.lCallDepth == 0) {
        g_ModLua.bBudgetExceeded = false;
        lua_sethook(g_ModLua.L, InstructionWatchdog, LUA_MASKCOUNT | (ModLuaLineEnabled() ? LUA_MASKLINE : 0), MOD_LUA_HOOK_STEP);
    }
}

// The error message with a stack traceback.
static int LuaErrorHandler(lua_State *L)
{
    const char *pszMsg = lua_tostring(L, 1);
    if (!pszMsg)
        pszMsg = luaL_typename(L, 1);
    luaL_traceback(L, L, pszMsg, 1);
    return 1;
}

void ReportLuaError(const char *pszModId, const char *pszContext, const char *pszMsg)
{
    if (!pszMsg)
        pszMsg = "error";
    const int32 lMod = ModLuaFindModIndex(pszModId);
    if (lMod >= 0) {
        ModContext &Mod = g_ModLua.aMods[lMod];
        Mod.lErrors++;
        SDL_snprintf(Mod.szLastError, sizeof(Mod.szLastError), "%s: %s", pszContext ? pszContext : "call", pszMsg);
    }
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[mod:%s] %s: %s", pszModId && pszModId[0] ? pszModId : "lua",
        pszContext ? pszContext : "call", pszMsg);
    // The console gets the first line; the traceback is in the log.
    char szFirst[200];
    size_t lLen = 0;
    while (pszMsg[lLen] && pszMsg[lLen] != '\n' && lLen + 1 < sizeof(szFirst)) {
        szFirst[lLen] = pszMsg[lLen];
        lLen++;
    }
    szFirst[lLen] = 0;
    ConsoleAddLog("[%s] %s: %s", pszModId && pszModId[0] ? pszModId : "lua", pszContext ? pszContext : "call", szFirst);
}

// Calls the function below nArgs arguments as mod pszModId. On an error the
// message is reported, the stack is left as it was below the function, and
// the result is false.
bool ProtectedCallError(lua_State *L, int nArgs, int nResults, const char *pszModId, const char *pszContext, char *pszError, size_t lErrorSize)
{
    char szOuterMod[sizeof(g_ModLua.szCurrentModId)];
    SDL_strlcpy(szOuterMod, g_ModLua.szCurrentModId, sizeof(szOuterMod));
    const int32 lOuterModIndex = g_ModLua.lCurrentMod;
    if (pszModId) {
        SDL_strlcpy(g_ModLua.szCurrentModId, pszModId, sizeof(g_ModLua.szCurrentModId));
        g_ModLua.lCurrentMod = ModLuaFindModIndex(pszModId);
    }
    const int lFunction = lua_gettop(L) - nArgs;
    lua_pushcfunction(L, LuaErrorHandler);
    lua_insert(L, lFunction);
    ModLuaProfileEnter(g_ModLua.lCurrentMod, pszContext);
    LuaCallBegin();
    const int lErr = lua_pcall(L, nArgs, nResults, lFunction);
    LuaCallEnd();
    ModLuaProfileLeave();
    lua_remove(L, lFunction);
    if (lErr != LUA_OK) {
        const char *pszMessage = lErr == LUA_ERRMEM ? "not enough memory" : lua_tostring(L, -1);
        ReportLuaError(g_ModLua.szCurrentModId, pszContext, pszMessage);
        if (pszError)
            SDL_strlcpy(pszError, pszMessage ? pszMessage : "error", lErrorSize);
        lua_pop(L, 1);
    }
    SDL_strlcpy(g_ModLua.szCurrentModId, szOuterMod, sizeof(g_ModLua.szCurrentModId));
    g_ModLua.lCurrentMod = lOuterModIndex;
    return lErr == LUA_OK;
}

bool ProtectedCall(lua_State *L, int nArgs, int nResults, const char *pszModId, const char *pszContext)
{
    return ProtectedCallError(L, nArgs, nResults, pszModId, pszContext, 0, 0);
}

// Pushes a callback's function. False (nothing pushed) when it is switched off.
bool PushCallback(lua_State *L, const SLuaCallback &Callback)
{
    if (Callback.lRef == LUA_NOREF || Callback.lRef == LUA_REFNIL || !SDL_strcmp(Callback.szModId, "@parked"))
        return false;
    lua_rawgeti(L, LUA_REGISTRYINDEX, Callback.lRef);
    return true;
}

void StoreCallback(lua_State *L, int lIndex, SLuaCallback *pCallback)
{
    lua_pushvalue(L, lIndex);
    SDL_strlcpy(pCallback->szModId, g_ModLua.szCurrentModId, sizeof(pCallback->szModId));
    pCallback->lRef = luaL_ref(L, LUA_REGISTRYINDEX);
    pCallback->lErrors = 0;
    pCallback->bLevel = g_ModLua.bLevelScope;
    pCallback->bScene = false;
    pCallback->lId = ++g_ModLua.lNextRegistration;
}

void ReleaseCallback(lua_State *L, SLuaCallback *pCallback)
{
    if (L && pCallback->lRef != LUA_NOREF && pCallback->lRef != LUA_REFNIL)
        luaL_unref(L, LUA_REGISTRYINDEX, pCallback->lRef);
    pCallback->lRef = LUA_NOREF;
}

// Registrations made by a deferred callback inherit the original mission scope.
bool CallScoped(lua_State *L, int nArgs, int nResults, const char *pszModId, const char *pszContext, bool bLevel)
{
    const bool bOuterScope = g_ModLua.bLevelScope;
    g_ModLua.bLevelScope = bLevel;
    const bool bOk = ProtectedCall(L, nArgs, nResults, pszModId, pszContext);
    g_ModLua.bLevelScope = bOuterScope;
    return bOk;
}

// Calls a callback pushed by PushCallback with nArgs arguments above it, and
// switches it off after MOD_LUA_MAX_CALLBACK_ERRORS errors.
bool CallCallback(lua_State *L, SLuaCallback *pCallback, int nArgs, int nResults, const char *pszContext)
{
    const uint64 id = pCallback->lId;
    char context[80];
    lua_Debug frame;
    if (g_ModLua.bProfileSources && lua_isfunction(L, -nArgs - 1)) {
        lua_pushvalue(L, -nArgs - 1);
        if (lua_getinfo(L, ">S", &frame)) {
            SDL_snprintf(context, sizeof(context), "%s %s:%d", pszContext ? pszContext : "call", frame.short_src, frame.linedefined);
            pszContext = context;
        }
    }
    const bool bOk = CallScoped(L, nArgs, nResults, pCallback->szModId, pszContext, pCallback->bLevel);
    if (bOk)
        return true;
    if (pCallback->lId != id || pCallback->lRef == LUA_NOREF)
        return false;
    if (++pCallback->lErrors >= MOD_LUA_MAX_CALLBACK_ERRORS) {
        ReleaseCallback(L, pCallback);
        g_ModLua.bSweepPending = true;
        ConsoleAddLog("[%s] %s switched off after %d errors (hot reload turns it back on)", pCallback->szModId,
            pszContext ? pszContext : "callback", MOD_LUA_MAX_CALLBACK_ERRORS);
    }
    return false;
}

lua_State *ModLuaNewState()
{
    lua_State *L = lua_newstate(LuaAllocate, 0, luaL_makeseed(0));
    if (L) {
        lua_atpanic(L, LuaPanic);
        lua_setwarnf(L, LuaWarning, 0);
        lua_sethook(L, InstructionWatchdog, LUA_MASKCOUNT | (ModLuaLineEnabled() ? LUA_MASKLINE : 0), MOD_LUA_HOOK_STEP);
    }
    return L;
}
