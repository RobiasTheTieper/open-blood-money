#include "engine/mods/_sdl/modluastate.h"

// These are engine events. Custom topics use a separate namespace and cannot
// impersonate engine lifecycle notifications.
#include "engine/mods/_sdl/lua/events.h"

static int32 Bucket(const char *event)
{
    uint32 hash = 5381;
    while (*event)
        hash = hash * 33 + static_cast<unsigned char>(*event++);
    return hash % SDL_arraysize(g_ModLua.aEventHeads);
}

static bool Active(const SLuaCallback &cb)
{
    return cb.lRef != LUA_NOREF && cb.lRef != LUA_REFNIL;
}

static void IndexListener(int32 index)
{
    auto &item = g_ModLua.aListeners[index];
    int32 *link = &g_ModLua.aEventHeads[Bucket(item.szEvent)];
    // Stable for equal priorities.
    while (*link && g_ModLua.aListeners[*link - 1].lPriority >= item.lPriority)
        link = &g_ModLua.aListeners[*link - 1].lNext;
    item.lNext = *link;
    *link = index + 1;
}

void ModLuaIndexListeners()
{
    SDL_zeroa(g_ModLua.aEventHeads);
    for (int32 i = 0; i < g_ModLua.lListenerCount; ++i)
        IndexListener(i);
}

static int32 Next(int32 link, const char *event)
{
    while (link) {
        const auto &item = g_ModLua.aListeners[link - 1];
        if (Active(item.Callback) && SDL_strcmp(item.szEvent, event) == 0)
            break;
        link = item.lNext;
    }
    return link;
}

static int32 First(const char *event)
{
    return Next(g_ModLua.aEventHeads[Bucket(event)], event);
}

bool ModLuaHasListeners(const char *event)
{
    return First(event) || First("*") || ModLuaTaskWaiting(event);
}

// Registration IDs survive array compaction. Disconnect only marks a slot;
// no array is moved under an executing callback.
template <class T, class F>
static void Sweep(T *entries, int32 &count, F callback, const char *owner, bool scene, bool level)
{
    int32 kept = 0;
    for (int32 i = 0; i < count; ++i) {
        SLuaCallback &cb = callback(entries[i]);
        if ((owner && !SDL_strcmp(owner, cb.szModId)) || (scene && cb.bScene) || (level && cb.bLevel))
            ReleaseCallback(g_ModLua.L, &cb);
        if (!Active(cb))
            continue;
        if (kept != i)
            entries[kept] = entries[i];
        ++kept;
    }
    count = kept;
}

void ModLuaSweep(const char *owner, bool scene, bool level)
{
    auto &s = g_ModLua;
    if (s.lCallDepth || (!s.bSweepPending && !owner && !scene && !level))
        return;
    auto callback = [](auto &e) -> SLuaCallback & { return e.Callback; };
    Sweep(s.aListeners, s.lListenerCount, callback, owner, scene, level);
    Sweep(s.aApiHooks, s.lApiHookCount, callback, owner, scene, level);
    Sweep(s.aMsgHooks, s.lMsgHookCount, callback, owner, scene, level);
    Sweep(s.aDisabled, s.lDisabledCount, callback, owner, scene, level);
    Sweep(s.aReplacements, s.lReplacementCount, [](auto &e) -> SLuaCallback & { return e.Table; }, owner, scene, level);
    Sweep(s.aDebugTabs, s.lDebugTabCount, callback, owner, scene, level);
    ModLuaIndexListeners();
    s.bSweepPending = false;
}

static int Disconnect(lua_State *L)
{
    uint64 id = lua_tointeger(L, lua_upvalueindex(1));
    auto release = [L, id](SLuaCallback &cb) {
        if (cb.lId != id || !Active(cb))
            return false;
        ReleaseCallback(L, &cb);
        g_ModLua.bSweepPending = true;
        return true;
    };
    auto &s = g_ModLua;
    bool found = false;
    for (int32 i = 0; !found && i < s.lListenerCount; ++i)
        found = release(s.aListeners[i].Callback);
    for (int32 i = 0; !found && i < s.lMsgHookCount; ++i)
        found = release(s.aMsgHooks[i].Callback);
    for (int32 i = 0; !found && i < s.lApiHookCount; ++i)
        found = release(s.aApiHooks[i].Callback);
    for (int32 i = 0; !found && i < s.lReplacementCount; ++i)
        found = release(s.aReplacements[i].Table);
    for (int32 i = 0; !found && i < s.lDisabledCount; ++i)
        found = release(s.aDisabled[i].Callback);
    for (int32 i = 0; !found && i < s.lDebugTabCount; ++i)
        found = release(s.aDebugTabs[i].Callback);
    lua_pushboolean(L, found);
    return 1;
}

int ModLuaSubscription(lua_State *L, const SLuaCallback &callback)
{
    lua_createtable(L, 0, 1);
    lua_pushinteger(L, callback.lId);
    lua_pushcclosure(L, Disconnect, 1);
    lua_setfield(L, -2, "disconnect");
    return 1;
}

const char *ModLuaCheckEvent(lua_State *L, int index)
{
    size_t size;
    const char *name = luaL_checklstring(L, index, &size);
    int best = 4;
    const char *suggestion = nullptr;
    if (size < 32 && size && size == SDL_strlen(name)) {
        for (auto event : s_events) {
            if (!SDL_strcmp(event, name))
                return name;
            int distance[32];
            for (size_t j = 0; j <= size; ++j)
                distance[j] = int(j);
            for (int i = 0; event[i]; ++i) {
                int prev = distance[0]++;
                for (size_t j = 1; j <= size; ++j) {
                    int old = distance[j];
                    distance[j] = SDL_min(prev + (name[j - 1] != event[i]), 1 + SDL_min(old, distance[j - 1]));
                    prev = old;
                }
            }
            if (distance[size] < best && *event != '*') {
                best = distance[size];
                suggestion = event;
            }
        }
    }
    if (suggestion)
        luaL_error(L, "unknown event '%s', did you mean '%s'?", name, suggestion);
    luaL_error(L, "unknown event '%s' (use obm.events.on for custom topics)", name);
    return nullptr;
}

// A callable table (including obm.log) is a valid listener. Keep its
// identity so obm.off(event, original) continues to work.
static void CheckListener(lua_State *L)
{
    if (lua_istable(L, 2) && luaL_getmetafield(L, 2, "__call") != LUA_TNIL) {
        bool callable = lua_isfunction(L, -1);
        lua_pop(L, 1);
        if (callable)
            return;
    }
    luaL_checktype(L, 2, LUA_TFUNCTION);
}

static int AddListener(lua_State *L, const char *pszEvent, bool once = false)
{
    CheckListener(L);
    bool scene = false;
    int priority = 0;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        lua_getfield(L, 3, "scope");
        const char *scope = luaL_optstring(L, -1, "mod");
        scene = !SDL_strcmp(scope, "scene");
        luaL_argcheck(L, scene || !SDL_strcmp(scope, "mod"), 3, "scope must be 'mod' or 'scene'");
        lua_pop(L, 1);
        lua_getfield(L, 3, "priority");
        auto value = luaL_optinteger(L, -1, 0);
        luaL_argcheck(L, value >= INT_MIN && value <= INT_MAX, 3, "invalid priority");
        priority = static_cast<int>(value);
        lua_pop(L, 1);
    }
    if (g_ModLua.lListenerCount >= MOD_LUA_MAX_LISTENERS)
        return luaL_error(L, "too many event listeners (limit %d)", MOD_LUA_MAX_LISTENERS);
    int32 index = g_ModLua.lListenerCount;
    SLuaListener &item = g_ModLua.aListeners[index];
    StoreCallback(L, 2, &item.Callback);
    item.Callback.bScene = scene;
    item.lPriority = priority;
    item.bOnce = once;
    SDL_strlcpy(item.szEvent, pszEvent, sizeof(item.szEvent));
    ++g_ModLua.lListenerCount;
    IndexListener(index);
    return ModLuaSubscription(L, item.Callback);
}

static int RemoveListener(lua_State *L, const char *pszEvent)
{
    CheckListener(L);
    for (int32 i = 0; i < g_ModLua.lListenerCount; i++) {
        SLuaListener &Item = g_ModLua.aListeners[i];
        if (SDL_strcmp(Item.szEvent, pszEvent) != 0 || SDL_strcmp(Item.Callback.szModId, g_ModLua.szCurrentModId) != 0 ||
            !PushCallback(L, Item.Callback))
            continue;
        const bool bSame = lua_rawequal(L, -1, 2) != 0;
        lua_pop(L, 1);
        if (!bSame)
            continue;
        ReleaseCallback(L, &Item.Callback);
        g_ModLua.bSweepPending = true;
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushboolean(L, 0);
    return 1;
}

int LuaObmOn(lua_State *L)
{
    return AddListener(L, ModLuaCheckEvent(L, 1));
}

int LuaObmOnce(lua_State *L)
{
    return AddListener(L, ModLuaCheckEvent(L, 1), true);
}

int LuaObmOff(lua_State *L)
{
    return RemoveListener(L, luaL_checkstring(L, 1));
}

// The interceptors are listeners under the name with MOD_LUA_INTERCEPT_PREFIX.
static const char *const s_apszInterceptNames[] = { "damage", "player_damage", "suspicion", "pickup", "disguise", "kill" };

static void InterceptEvent(lua_State *L, char *pszOut, size_t lSize)
{
    const char *pszName = luaL_checkstring(L, 1);
    bool bKnown = false;
    for (size_t i = 0; i < SDL_arraysize(s_apszInterceptNames); i++)
        bKnown = bKnown || SDL_strcmp(pszName, s_apszInterceptNames[i]) == 0;
    if (!bKnown)
        luaL_argerror(L, 1, "\"damage\", \"player_damage\", \"suspicion\", \"pickup\", \"disguise\" or \"kill\"");
    SDL_snprintf(pszOut, lSize, "%c%s", MOD_LUA_INTERCEPT_PREFIX, pszName);
}

int LuaObmIntercept(lua_State *L)
{
    char szEvent[32];
    InterceptEvent(L, szEvent, sizeof(szEvent));
    return AddListener(L, szEvent);
}

int LuaObmUnintercept(lua_State *L)
{
    char szEvent[32];
    InterceptEvent(L, szEvent, sizeof(szEvent));
    return RemoveListener(L, szEvent);
}

bool ModInterceptActive(const char *pszName)
{
    char name[32];
    SDL_snprintf(name, sizeof(name), "%c%s", MOD_LUA_INTERCEPT_PREFIX, pszName);
    return g_ModLua.L && g_ModLua.bSceneLoadedFired && First(name);
}

// Traverse on the Lua stack so a deeply nested topic never consumes the C
// call stack. Each open table contributes (source, copy, current key). The
// memo holds false while visiting a table, then its copy for repeated links.
void ModLuaCopyArg(lua_State *L, int index)
{
    if (!lua_istable(L, index)) {
        int type = lua_type(L, index);
        if (type != LUA_TNIL && type != LUA_TBOOLEAN && type != LUA_TNUMBER && type != LUA_TSTRING)
            luaL_error(L, "event payload must contain plain data");
        lua_pushvalue(L, index);
        return;
    }
    index = lua_absindex(L, index);
    luaL_checkstack(L, 8, "event payload");
    lua_newtable(L);
    const int memo = lua_gettop(L);
    lua_pushvalue(L, index);
    while (true) {
        luaL_checkstack(L, 8, "event payload");
        lua_pushvalue(L, -1);
        lua_pushboolean(L, false);
        lua_rawset(L, memo);
        lua_newtable(L);
        lua_pushnil(L);
        while (true) {
            if (lua_next(L, -3)) {
                if (lua_type(L, -2) != LUA_TSTRING && !lua_isinteger(L, -2))
                    luaL_error(L, "event keys must be integers or strings");
                if (lua_istable(L, -1)) {
                    lua_pushvalue(L, -1);
                    lua_rawget(L, memo);
                    if (lua_isnil(L, -1)) {
                        lua_pop(L, 1);
                        break; // Descend into this child.
                    }
                    if (!lua_toboolean(L, -1))
                        luaL_error(L, "cyclic event payload");
                    lua_replace(L, -2);
                } else {
                    int type = lua_type(L, -1);
                    if (type != LUA_TBOOLEAN && type != LUA_TNUMBER && type != LUA_TSTRING)
                        luaL_error(L, "event payload must contain plain data");
                }
            } else {
                // Source and finished copy are on top. Publish to the memo,
                // then place the copy in the parent just like a scalar value.
                lua_pushvalue(L, -2);
                lua_pushvalue(L, -2);
                lua_rawset(L, memo);
                lua_remove(L, -2);
                if (lua_gettop(L) == memo + 1) {
                    lua_remove(L, memo);
                    return;
                }
            }
            lua_pushvalue(L, -2);
            lua_insert(L, -2);
            lua_rawset(L, -4);
        }
    }
}

// Merge priority-ordered chains. Copy their indices so registrations made
// during delivery only participate in a subsequent dispatch.
static int Snapshot(const char *name, int32 *indices, bool wildcard)
{
    int32 a = First(name), b = wildcard ? First("*") : 0;
    int count = 0;
    auto items = g_ModLua.aListeners;
    while (a || b) {
        bool takeA = !b || (a && (items[a - 1].lPriority > items[b - 1].lPriority || (items[a - 1].lPriority == items[b - 1].lPriority && a < b)));
        auto &link = takeA ? a : b;
        indices[count++] = link - 1;
        link = Next(items[link - 1].lNext, takeA ? name : "*");
    }
    return count;
}

void FireIntercept(const char *pszName, int nArgs, bool (*pfnResult)(lua_State *, int, void *), void *pUser)
{
    lua_State *L = g_ModLua.L;
    if (!L)
        return;
    char event[32];
    SDL_snprintf(event, sizeof(event), "%c%s", MOD_LUA_INTERCEPT_PREFIX, pszName);
    const int first = lua_gettop(L) - nArgs + 1;
    int32 slots[MOD_LUA_MAX_LISTENERS];
    int count = Snapshot(event, slots, false);
    for (int i = 0; i < count; ++i) {
        auto &cb = g_ModLua.aListeners[slots[i]].Callback;
        if (!PushCallback(L, cb))
            continue;
        for (int a = 0; a < nArgs; a++)
            ModLuaCopyArg(L, first + a);
        if (!CallCallback(L, &cb, nArgs, 1, pszName))
            continue;
        bool proceed = pfnResult(L, first, pUser);
        lua_pop(L, 1);
        if (!proceed)
            break;
    }
    lua_settop(L, first - 1);
    ModLuaSweep();
}

static int Dispatch(lua_State *L, const char *name, int nArgs, const char *owner, bool custom)
{
    int first = lua_gettop(L) - nArgs + 1;
    int32 slots[MOD_LUA_MAX_LISTENERS];
    int count = Snapshot(name, slots, !custom);
    if (!custom)
        ModLuaWakeEvent(L, name, first, nArgs, owner);
    bool init = !custom && !SDL_strcmp(name, "init");
    int called = 0;
    for (int i = 0; i < count; ++i) {
        auto &item = g_ModLua.aListeners[slots[i]];
        auto &cb = item.Callback;
        auto mod = init ? FindModRecord(cb.szModId) : nullptr;
        if ((mod && mod->bFailed) || (owner && SDL_strcmp(owner, cb.szModId)) || !PushCallback(L, cb))
            continue;
        if (item.bOnce) {
            ReleaseCallback(L, &cb);
            g_ModLua.bSweepPending = true;
        }
        bool all = item.szEvent[0] == '*';
        if (all)
            lua_pushstring(L, name);
        for (int a = 0; a < nArgs; ++a)
            ModLuaCopyArg(L, first + a);
        int32 depth = g_ModLua.lUiScopeDepth;
        if (!CallCallback(L, &cb, nArgs + all, 0, name) && mod)
            mod->bFailed = true;
        if (g_ModLua.bInUiDraw)
            ModUiScopeUnwind(depth);
        ++called;
    }
    lua_settop(L, first - 1);
    if (init && owner) {
        auto mod = FindModRecord(owner);
        if (mod && mod->bFailed && mod->lEnvRef != LUA_NOREF)
            ModLuaClearOwner(owner);
    }
    ModLuaSweep();
    return called;
}

void FireEvent(const char *pszEvent, int nArgs, const char *owner, lua_State *thread)
{
    if (g_ModLua.L)
        Dispatch(thread ? thread : g_ModLua.L, pszEvent, nArgs, owner, false);
}

static void Topic(lua_State *L, char (&name)[96])
{
    size_t len;
    const char *topic = luaL_checklstring(L, 1, &len);
    const char *dot = SDL_strchr(topic, '.');
    luaL_argcheck(L, len && len + 2 <= sizeof(name) && len == SDL_strlen(topic) && dot && dot != topic && dot[1], 1, "expected a namespaced topic like weather.changed");
    SDL_snprintf(name, sizeof(name), "@%s", topic);
}

static int OnTopic(lua_State *L)
{
    char name[96];
    Topic(L, name);
    return AddListener(L, name);
}

static int EmitTopic(lua_State *L)
{
    char name[96];
    Topic(L, name);
    lua_settop(L, 2);
    ModLuaCopyArg(L, 2); // Validate the full payload before any listener runs.
    lua_pushstring(L, g_ModLua.szCurrentModId);
    int count = Dispatch(L, name, 2, nullptr, true);
    lua_pushinteger(L, count);
    return 1;
}

void ModLuaRegisterEvents(lua_State *L)
{
    static const luaL_Reg topics[] = OBM_REG_topics;
    ModLuaAddNamespace(L, "events", topics);
}
