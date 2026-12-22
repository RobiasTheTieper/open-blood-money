// No renderer, disc or game save is needed. The Python driver sets up private
// mod roots, user data and manifests and supplies the Lua assertions.
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modhooks.h"
#include "hitman3/gui/_sdl/saveinternal.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "engine/system/actions_new.h"
#include <stdio.h>

static bool Run(const char *id, const char *path) {
    auto L = g_ModLua.L;
    auto mod = FindModRecord(id);
    if (!mod || mod->bFailed) {
        fprintf(stderr, "missing or failed environment %s\n", id);
        return false;
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, mod->lEnvRef);
    if (luaL_loadfilex(L, path, "t") != LUA_OK) {
        fprintf(stderr, "%s\n", lua_tostring(L, -1));
        return false;
    }
    lua_pushvalue(L, -2);
    lua_setupvalue(L, -2, 1);
    lua_remove(L, -2);
    return ProtectedCall(L, 0, 0, id, path) && !lua_gettop(L);
}

static int ReadNothing(lua_State *) {
    return 0;
}

// The briefing runs a level's mission before the level does. That run must
// leave nothing behind that keeps the level's own from working.
static bool Preview() {
    SModLevelDef level;
    SDL_zero(level);
    SDL_strlcpy(level.szId, "night", sizeof(level.szId));
    SDL_strlcpy(level.szModId, "alpha", sizeof(level.szModId));
    SDL_strlcpy(level.szMission, "scripts/mission.lua", sizeof(level.szMission));
    ModLuaPreviewMission(level, ReadNothing);
    if (!Run("alpha", "preview.lua"))
        return false;
    lua_pushnumber(g_ModLua.L, 0.1);
    FireEvent("frame", 1);
    return Run("alpha", "previewed.lua");
}

static bool Exercise() {
    auto L = g_ModLua.L;
    if (!L || !Run("alpha", "before.lua"))
        return false;
    char *saved = nullptr;
    if (!PortModSaveDataText(saved) || !saved || !Run("alpha", "mutate.lua")) {
        SDL_free(saved);
        return false;
    }
    PortModOnGameLoading(2, ModJsonParse(saved, SDL_strlen(saved)));
    SDL_free(saved);
    ModLuaSaveFrame(false);
    if (!Run("alpha", "pending.lua"))
        return false;
    ModLuaSaveFrame(true);
    if (!Run("alpha", "restored.lua"))
        return false;
    g_ModLua.bSceneLoadedFired = true;
    SDL_strlcpy(g_ModLua.szLastScene, "test", sizeof(g_ModLua.szLastScene));
    lua_pushliteral(L, "test");
    FireEvent("scene_loaded", 1);
    lua_newtable(L);
    lua_pushliteral(L, "original");
    lua_setfield(L, -2, "name");
    FireEvent("spotted", 1);
    if (!Run("alpha", "break.lua"))
        return false;
    for (int i = 0; i < 8; ++i) {
        if (!Run("alpha", "churn.lua"))
            return false;
        ModRuntimeTasksFrame();
        ModLuaTasksBeginFrame(0.1f);
        ModLuaTasksFrame();
        if (i == 0 && !Run("alpha", "step.lua"))
            return false;
        if (i == 2 && !Run("alpha", "watch.lua"))
            return false;
        if (i == 3 && !Run("alpha", "outside.lua"))
            return false;
        lua_pushnumber(L, 0.1);
        FireEvent("frame", 1);
    }
    if (!SDL_SaveFile("user/mod_saves/alpha/recover.json", "{", 1))
        return false;
    if (!Run("alpha", "after.lua") || !Run("console", "other.lua"))
        return false;
    // Only the private test fixture is edited. Recovery should load the
    // fixed entry from disk without running any other mod's init again.
    if (!SDL_CopyFile("repaired.lua", "mods/broken/scripts/main.lua"))
        return false;
    g_ModLua.bMissionReady = true;
    ModLuaReloadPending();
    ModLuaTasksBeginFrame(0.1f);
    ModLuaTasksFrame();
    if (!Run("alpha", "reload.lua") || !Run("console", "other.lua"))
        return false;
    // Simulate two watcher ticks without relying on wall-clock timing.
    g_ModLua.bWatchFiles = true;
    ModLuaReloadPending();
    if (!SDL_CopyFile("repaired.lua", "mods/initbad/scripts/main.lua"))
        return false;
    g_ModLua.lNextFilePoll = 0;
    ModLuaReloadPending();
    g_ModLua.bWatchFiles = false;
    if (!Run("dependent", "recovered.lua"))
        return false;
    const char *entry = "mods/alpha/scripts/main.lua";
    if (!SDL_CopyFile(entry, "good.lua") || !SDL_CopyFile("bad.lua", entry))
        return false;
    FindModRecord("alpha")->bReloadRequested = true;
    ModLuaReloadPending();
    if (!Run("alpha", "rollback.lua") || !SDL_CopyFile("good.lua", entry))
        return false;
    lua_gc(L, LUA_GCCOLLECT);
    size_t initialHeap = g_ModLua.lHeapBytes;
    const char *cycles = SDL_getenv("OBM_RELOAD_CYCLES");
    const int count = cycles ? SDL_max(32, SDL_atoi(cycles)) : 32;
    const auto start = SDL_GetTicksNS();
    for (int i = 0; i < count; ++i) {
        ModLuaReloadPending();
        ModLuaTasksBeginFrame(0.1f);
        ModLuaTasksFrame();
        if (!Run("alpha", "rollback.lua"))
            return false;
    }
    lua_gc(L, LUA_GCCOLLECT);
    double ms = static_cast<double>(SDL_GetTicksNS() - start) / 1000000.0 / count;
    fprintf(stdout, "%d reloads, %.3f ms per reload, %zu bytes live\n", count, ms, g_ModLua.lHeapBytes);
    if (ms > 250.0) {
        fprintf(stderr, "Lua reload exceeded the 250 ms regression budget\n");
        return false;
    }
    // Allow growth in Lua's interned string and registry capacities, but
    // retaining even one complete discarded environment exceeds this margin.
    if (g_ModLua.lHeapBytes > initialHeap + 65536) {
        fprintf(stderr, "Lua retained %zu bytes after reload churn\n", g_ModLua.lHeapBytes - initialHeap);
        return false;
    }
    if (!Preview())
        return false;
    ModRuntimeSceneUnload();
    if (!Run("alpha", "unloaded.lua") || lua_gettop(L))
        return false;
    // A fresh campaign with identical progression invalidates pending and live data.
    static const char snapshot[] = "{\"alpha\":\"123\"}";
    sProfileHeader header = {};
    SaveStorage::BeginCampaign(header, 0, 0);
    PortModOnGameLoading(2, ModJsonParse(snapshot, sizeof(snapshot) - 1));
    SaveStorage::BeginCampaign(header, 0, 0);
    ModLuaSaveFrame(true);
    char *stale = nullptr;
    bool ok = PortModSaveDataText(stale) && !stale;
    SDL_free(stale);
    return ok;
}

int main(int argc, char **argv) {
    if (argc == 2 && !SDL_strcmp(argv[1], "--bindings")) {
        for (auto *block = Action::ZStaticBinds::GetFirst(); block; block = block->GetNext())
            printf("%s\n", block->GetBinds());
        return 0;
    }
    if (!SDL_Init(SDL_INIT_EVENTS))
        return 2;
    ModManagerInit(false);
    ModRuntimeInit();
    bool ok = true;
    if (argc == 4 && !SDL_strcmp(argv[1], "--simulate")) {
        auto L = g_ModLua.L;
        auto mod = FindModRecord(argv[2]);
        ok = L && mod && !mod->bFailed;
        if (ok) {
            g_ModLua.bSceneLoadedFired = true;
            SDL_strlcpy(g_ModLua.szLastScene, "sim", sizeof(g_ModLua.szLastScene));
            lua_pushliteral(L, "sim");
            FireEvent("scene_loaded", 1);
            lua_pushliteral(L, "sim");
            lua_pushboolean(L, false);
            FireEvent("mission_ready", 2);
            ok = Run(argv[2], "contract.lua");
            for (int frame = 0; ok && frame < SDL_atoi(argv[3]); ++frame) {
                ModLuaTasksBeginFrame(1.f / 60);
                ModLuaTasksFrame();
                lua_pushnumber(L, 1. / 60);
                FireEvent("frame", 1);
            }
            ModRuntimeSceneUnload();
            ok = ok && !mod->lErrors;
        }
    } else if (argc > 1) {
        for (int i = 1; i < argc; ++i) {
            auto mod = FindModRecord(argv[i]);
            if (!mod || mod->bFailed || mod->lErrors || !Run(argv[i], "contract.lua")) {
                fprintf(stderr, "failed to initialize %s\n", argv[i]);
                ok = false;
            }
        }
    } else
        ok = Exercise();
    ModRuntimeShutdown();
    ModManagerShutdown();
    SDL_Quit();
    return ok ? 0 : 1;
}
