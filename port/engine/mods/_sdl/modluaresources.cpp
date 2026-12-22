#include "engine/mods/_sdl/modglb.h"
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modluaswap.h"

const char *ModLuaResourceId(lua_State *L, int index, size_t capacity)
{
    size_t length;
    const char *id = luaL_checklstring(L, index, &length);
    luaL_argcheck(L, length && length < capacity && length == SDL_strlen(id), index, "invalid resource id");
    return id;
}

// Ownership is a default for cleanup, not a permission boundary.
const char *ModLuaOwnerArg(lua_State *L)
{
    const char *owner = luaL_optstring(L, 1, g_ModLua.szCurrentModId);
    return SDL_strcmp(owner, "*") ? owner : nullptr;
}

void ModLuaClearLights(const char *owner)
{
    for (auto &light : g_ModLua.aDynLights)
        if (light.bActive && (!owner || !SDL_strcmp(light.szOwner, owner)))
            SDL_zero(light);
}

void ModLuaClearGhosts(const char *owner)
{
    for (auto &ghost : g_ModLua.aGhosts) {
        if (ghost.bActive && (!owner || !SDL_strcmp(ghost.szOwner, owner))) {
            SDL_free(ghost.pFrames);
            SDL_zero(ghost);
        }
    }
}

void ModLuaUpdateVisibility()
{
    g_ModLua.bUiVisible = false;
    for (const auto &mod : g_ModLua.aMods)
        g_ModLua.bUiVisible |= mod.bUiVisible;
}

void ModLuaClearOwner(const char *owner)
{
    lua_State *L = g_ModLua.L;
    auto mod = FindModRecord(owner);
    if (mod)
        ModLuaResetLibrary(*mod, true);
    ModLuaReleaseFonts(owner);
    ModLuaReleaseObstacles(owner, false);
    ModLuaReleaseLocks(owner, false);
    ModLuaReleaseObjectives(owner, false);
    ModLuaRemoveMap(owner);
    ModLuaClearTasks(owner);
    ModLuaClearDevTasks(owner);
    ModLuaClearCoroutines(owner, false);
    ModLuaSweep(owner);
    ModLuaClearLights(owner);
    ModLuaClearGhosts(owner);
    ClearProjectiles(L, owner);
    ModPropsClearOwner(owner);
    if (ModModelsClearOwner(owner))
        ModLuaModelsChanged();
    for (auto &image : g_ModLua.aHudImages) {
        if (!SDL_strcmp(image.szOwner, owner)) {
            if (g_pModLuaGpuDevice && image.pTexture) {
                ModDropDecals(image.pTexture);
                SDL_ReleaseGPUTexture(g_pModLuaGpuDevice, image.pTexture);
            }
            SDL_zero(image);
        }
    }
    ModNetClose(owner);
    for (int32 i = 0; i < MOD_LUA_MAX_ACTIONS; ++i) {
        auto &action = g_ModLua.aActions[i];
        if (action.bActive && !SDL_strcmp(action.szModId, owner)) {
            ReleaseCallback(L, &action.Callback);
            SDL_zero(action);
            if (g_ModLua.lNearestAction == i)
                g_ModLua.lNearestAction = -1;
        }
    }
    if (!mod)
        return;
    if (mod->bFailed)
        mod->bReloadRequested = false;
    SDL_free(mod->pRecFrames);
    mod->pRecFrames = nullptr;
    mod->bRecordingGhost = false;
    mod->bUiVisible = false;
    ModLuaUpdateVisibility();
    ModLuaReleasePause(*mod);
    mod->lRecCount = 0;
    mod->fTimeScaleCap = 0;
    mod->fLookScale = mod->fTimeScale = 1;
    ModLuaUpdateScales();
    luaL_unref(L, LUA_REGISTRYINDEX, mod->lExportsRef);
    luaL_unref(L, LUA_REGISTRYINDEX, mod->lSourcesRef);
    luaL_unref(L, LUA_REGISTRYINDEX, mod->lResetRef);
    luaL_unref(L, LUA_REGISTRYINDEX, mod->lInteractionsRef);
    luaL_unref(L, LUA_REGISTRYINDEX, mod->lFeaturesRef);
    luaL_unref(L, LUA_REGISTRYINDEX, mod->lModulesRef);
    luaL_unref(L, LUA_REGISTRYINDEX, mod->lEnvRef);
    mod->lExportsRef = mod->lSourcesRef = mod->lResetRef = mod->lInteractionsRef = mod->lFeaturesRef = mod->lModulesRef = mod->lEnvRef = LUA_NOREF;
}

void ModLuaSwapBindings(const char *id)
{
    auto swap = [id](auto &field) { SwapLuaOwner(field, sizeof(field), id); };
    auto &s = g_ModLua;
    for (int32 i = 0; i < s.lListenerCount; ++i)
        swap(s.aListeners[i].Callback.szModId);
    for (int32 i = 0; i < s.lApiHookCount; ++i)
        swap(s.aApiHooks[i].Callback.szModId);
    for (int32 i = 0; i < s.lMsgHookCount; ++i)
        swap(s.aMsgHooks[i].Callback.szModId);
    for (int32 i = 0; i < s.lReplacementCount; ++i)
        swap(s.aReplacements[i].Table.szModId);
    for (int32 i = 0; i < s.lDisabledCount; ++i)
        swap(s.aDisabled[i].Callback.szModId);
    for (int32 i = 0; i < s.lDebugTabCount; ++i)
        swap(s.aDebugTabs[i].Callback.szModId);
    for (int32 i = 0; i < s.lCoroutineCount; ++i)
        swap(s.aCoroutines[i].szModId);
    for (auto &image : s.aHudImages)
        swap(image.szOwner);
    for (auto &light : s.aDynLights)
        swap(light.szOwner);
    for (auto &ghost : s.aGhosts)
        swap(ghost.szOwner);
    for (auto &action : s.aActions) {
        swap(action.szModId);
        swap(action.Callback.szModId);
    }
    for (auto &projectile : s.aProjectiles)
        swap(projectile.szModId);
    ModLuaReleaseLocks(id, true);
    ModLuaReleaseObjectives(id, true);
    ModLuaSwapMap(id);
    ModLuaSwapFonts(id);
    ModLuaReleaseObstacles(id, true);
    ModLuaSwapTasks(id);
    ModLuaSwapDevTasks(id);
    ModLuaSwapModels(id);
    ModLuaSwapSockets(id);
}
