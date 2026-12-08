#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modhooks.h"
#include "hitman3/gui/gui.h"

enum {
    MOD_EVENTS_MAX_QUEUED = 64,
    MOD_EVENTS_MAX_ITEMS = 128,
    MOD_EVENTS_MAX_DOORS = 256,
    MOD_EVENTS_DAMAGE_SOURCES = 32,
    MOD_EVENTS_FIRST_OBJECTIVE = 1,
    MOD_EVENTS_LAST_OBJECTIVE = 8
};

enum EModQueuedEvent {
    MOD_EVENT_PLAYER_DAMAGED,
    MOD_EVENT_ACTOR_DAMAGED,
    MOD_EVENT_BODY_FOUND
};

enum EModObjectiveState {
    MOD_OBJECTIVE_UNKNOWN = -1,
    MOD_OBJECTIVE_NONE = 0,
    MOD_OBJECTIVE_OPEN = 1,
    MOD_OBJECTIVE_COMPLETED = 2,
    MOD_OBJECTIVE_HIDDEN = 3
};

enum {
    MOD_DOOR_LOCKED = 1,
    MOD_DOOR_OPEN = 2
};

struct SModQueuedEvent {
    int32 eType;
    REF rSubject;
    REF rSource;
    float fAmount;
};

struct SModEventsState {
    bool bPrimed;
    int32 lTensionLevel;
    REF rOutfit;
    bool bPauseMenu;
    int32 alObjectives[MOD_EVENTS_LAST_OBJECTIVE + 1];
    REF arItems[MOD_EVENTS_MAX_ITEMS];
    int32 lItemCount;
    REF arDoors[MOD_EVENTS_MAX_DOORS];
    uint8 alDoorStates[MOD_EVENTS_MAX_DOORS];
    int32 lDoorCount;
    SModQueuedEvent aQueue[MOD_EVENTS_MAX_QUEUED];
    int32 lQueueCount;
    REF arDamaged[MOD_EVENTS_DAMAGE_SOURCES];
    REF arDamageSources[MOD_EVENTS_DAMAGE_SOURCES];
    int32 lNextDamageSource;
};

static SModEventsState s_Events;

static void QueueEvent(int32 eType, REF rSubject, REF rSource, float fAmount)
{
    if (!g_ModLua.L || !g_ModLua.bSceneLoadedFired || s_Events.lQueueCount >= MOD_EVENTS_MAX_QUEUED)
        return;
    SModQueuedEvent &Event = s_Events.aQueue[s_Events.lQueueCount++];
    Event.eType = eType;
    Event.rSubject = rSubject;
    Event.rSource = rSource;
    Event.fAmount = fAmount;
}

void PortModOnPlayerDamaged(float fDamage, REF rSource)
{
    QueueEvent(MOD_EVENT_PLAYER_DAMAGED, 0, rSource, fDamage);
}

void PortModNoteDamageSource(REF rActor, REF rSource)
{
    const int32 lSlot = s_Events.lNextDamageSource;
    s_Events.arDamaged[lSlot] = rActor;
    s_Events.arDamageSources[lSlot] = rSource;
    s_Events.lNextDamageSource = (lSlot + 1) % MOD_EVENTS_DAMAGE_SOURCES;
}

static REF TakeDamageSource(REF rActor, bool bByHitman)
{
    for (int32 i = 0; i < MOD_EVENTS_DAMAGE_SOURCES; i++) {
        if (s_Events.arDamaged[i] == rActor) {
            const REF rSource = s_Events.arDamageSources[i];
            s_Events.arDamaged[i] = 0;
            return rSource;
        }
    }
    ZHitman3 *pHitman = bByHitman ? ModHitman() : 0;
    return pHitman ? pHitman->GetRef() : 0;
}

void PortModOnActorDamaged(REF rActor, float fDamage, bool bByHitman)
{
    if (fDamage > 0.0f)
        QueueEvent(MOD_EVENT_ACTOR_DAMAGED, rActor, TakeDamageSource(rActor, bByHitman), fDamage);
}

void PortModOnBodyFound(REF rBody, REF rFinder)
{
    QueueEvent(MOD_EVENT_BODY_FOUND, rBody, rFinder, 0.0f);
}

static void PushRefOrNil(lua_State *L, REF rRef)
{
    if (rRef && ModRefToGeom(rRef))
        lua_pushinteger(L, static_cast<lua_Integer>(rRef));
    else
        lua_pushnil(L);
}

static void PushActorOrRef(lua_State *L, REF rActor)
{
    ZGEOM *pGeom = ModRefToGeom(rActor);
    if (pGeom && IsGeomType<ZHM3Actor>(pGeom))
        PushActorTable(L, static_cast<ZHM3Actor *>(pGeom));
    else
        lua_pushinteger(L, static_cast<lua_Integer>(rActor));
}

static void PushItem(lua_State *L, REF rItem)
{
    ZGEOM *pGeom = ModRefToGeom(rItem);
    lua_createtable(L, 0, 5);
    if (pGeom && IsGeomType<ZItem>(pGeom)) {
        ModPushItemIdentity(L, pGeom);
        return;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(rItem));
    lua_setfield(L, -2, "ref");
}

static void FireQueued(const SModQueuedEvent &Event)
{
    lua_State *L = g_ModLua.L;
    if (Event.eType == MOD_EVENT_PLAYER_DAMAGED) {
        lua_pushnumber(L, Event.fAmount);
        PushRefOrNil(L, Event.rSource);
        FireEvent("player_damaged", 2);
    } else if (Event.eType == MOD_EVENT_ACTOR_DAMAGED) {
        PushActorOrRef(L, Event.rSubject);
        lua_pushnumber(L, Event.fAmount);
        PushRefOrNil(L, Event.rSource);
        FireEvent("actor_damaged", 3);
    } else if (Event.eType == MOD_EVENT_BODY_FOUND) {
        PushActorOrRef(L, Event.rSubject);
        PushRefOrNil(L, Event.rSource);
        FireEvent("body_found", 2);
    }
}

static void FireQueue()
{
    SModQueuedEvent aQueue[MOD_EVENTS_MAX_QUEUED];
    const int32 lCount = s_Events.lQueueCount;
    SDL_memcpy(aQueue, s_Events.aQueue, sizeof(SModQueuedEvent) * lCount);
    s_Events.lQueueCount = 0;
    for (int32 i = 0; i < lCount && g_ModLua.L; i++)
        FireQueued(aQueue[i]);
}

static int32 ObjectiveState(ZHM3LevelControl *pLevel, int32 lObjective)
{
    if (!pLevel->ObjectiveExists(lObjective, true))
        return MOD_OBJECTIVE_NONE;
    if (pLevel->IsObjectiveCompleted(lObjective))
        return MOD_OBJECTIVE_COMPLETED;
    if (!pLevel->ObjectiveExists(lObjective, false))
        return MOD_OBJECTIVE_HIDDEN;
    return MOD_OBJECTIVE_OPEN;
}

static const char *ObjectiveStateName(int32 lState)
{
    if (lState == MOD_OBJECTIVE_COMPLETED)
        return "completed";
    if (lState == MOD_OBJECTIVE_HIDDEN)
        return "hidden";
    if (lState == MOD_OBJECTIVE_OPEN)
        return "open";
    return "none";
}

static uint8 DoorState(CDoorBase *pDoor)
{
    uint8 lState = 0;
    if (pDoor->IsLocked())
        lState |= MOD_DOOR_LOCKED;
    if (SDL_fabsf(pDoor->m_fPercentOpen) > 0.01f)
        lState |= MOD_DOOR_OPEN;
    return lState;
}

static void ListDoors()
{
    s_Events.lDoorCount = 0;
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return;
    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase && s_Events.lDoorCount < MOD_EVENTS_MAX_DOORS;
        g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pGeom = pBase->m_pExtraGeom;
        CDoorBase *pDoor = FindDoorEvent(pGeom);
        if (!pDoor)
            continue;
        s_Events.arDoors[s_Events.lDoorCount] = pGeom->GetRef();
        s_Events.alDoorStates[s_Events.lDoorCount] = DoorState(pDoor);
        s_Events.lDoorCount++;
    }
}

static int32 ReadInventory(ZHitman3 *pHitman, REF *pItems)
{
    REFTAB *pInventory = pHitman->InitInventoryPtr() ? pHitman->GetInventory() : 0;
    if (!pInventory)
        return 0;
    int32 lCount = 0;
    RefRun Run;
    pInventory->RunInitNxtRef(&Run);
    for (REF rItem = pInventory->RunNxtRef(&Run); Run._RunPtr && lCount < MOD_EVENTS_MAX_ITEMS; rItem = pInventory->RunNxtRef(&Run)) {
        if (rItem)
            pItems[lCount++] = rItem;
    }
    return lCount;
}

static bool HasRef(const REF *pRefs, int32 lCount, REF rRef)
{
    for (int32 i = 0; i < lCount; i++) {
        if (pRefs[i] == rRef)
            return true;
    }
    return false;
}

static void Prime(ZHitman3 *pHitman, ZOSD *pOsd, ZGui *pGui, ZHM3LevelControl *pLevel)
{
    s_Events.lTensionLevel = PortOsdTensionLevel(pOsd);
    s_Events.rOutfit = pHitman->GetCurrentSuit() ? pHitman->GetCurrentSuit()->GetRef() : 0;
    s_Events.bPauseMenu = pGui && pGui->IsIngameMenuOpen();
    for (int32 i = MOD_EVENTS_FIRST_OBJECTIVE; i <= MOD_EVENTS_LAST_OBJECTIVE; i++)
        s_Events.alObjectives[i] = pLevel ? ObjectiveState(pLevel, i) : MOD_OBJECTIVE_UNKNOWN;
    s_Events.lItemCount = ReadInventory(pHitman, s_Events.arItems);
    ListDoors();
    s_Events.bPrimed = true;
}

static void PollTension(ZOSD *pOsd)
{
    const int32 lLevel = PortOsdTensionLevel(pOsd);
    if (lLevel == s_Events.lTensionLevel)
        return;
    const int32 lPrevious = s_Events.lTensionLevel;
    s_Events.lTensionLevel = lLevel;
    lua_pushstring(g_ModLua.L, SuspicionLevelName(lLevel));
    lua_pushstring(g_ModLua.L, SuspicionLevelName(lPrevious));
    FireEvent("alert_changed", 2);
}

static void PollOutfit(ZHitman3 *pHitman)
{
    ZHM3HmAs *pSuit = pHitman->GetCurrentSuit();
    const REF rOutfit = pSuit ? pSuit->GetRef() : 0;
    if (rOutfit == s_Events.rOutfit)
        return;
    s_Events.rOutfit = rOutfit;
    if (!pSuit)
        return;
    PushOutfit(g_ModLua.L, pSuit, pHitman);
    FireEvent("disguise_changed", 1);
}

static void PollPauseMenu(ZGui *pGui)
{
    const bool bOpen = pGui && pGui->IsIngameMenuOpen();
    if (bOpen == s_Events.bPauseMenu)
        return;
    s_Events.bPauseMenu = bOpen;
    lua_pushboolean(g_ModLua.L, bOpen ? 1 : 0);
    FireEvent("pause_menu", 1);
}

static void PollObjectives(ZHM3LevelControl *pLevel)
{
    if (!pLevel)
        return;
    for (int32 i = MOD_EVENTS_FIRST_OBJECTIVE; i <= MOD_EVENTS_LAST_OBJECTIVE; i++) {
        const int32 lState = ObjectiveState(pLevel, i);
        const int32 lPrevious = s_Events.alObjectives[i];
        s_Events.alObjectives[i] = lState;
        if (lPrevious == MOD_OBJECTIVE_UNKNOWN || lPrevious == lState || lState == MOD_OBJECTIVE_NONE)
            continue;
        lua_pushinteger(g_ModLua.L, i);
        lua_pushstring(g_ModLua.L, ObjectiveStateName(lState));
        FireEvent("objective_changed", 2);
    }
}

static void PollInventory(ZHitman3 *pHitman)
{
    REF arItems[MOD_EVENTS_MAX_ITEMS];
    REF arPrevious[MOD_EVENTS_MAX_ITEMS];
    const int32 lCount = ReadInventory(pHitman, arItems);
    const int32 lPrevious = s_Events.lItemCount;
    SDL_memcpy(arPrevious, s_Events.arItems, sizeof(REF) * lPrevious);
    SDL_memcpy(s_Events.arItems, arItems, sizeof(REF) * lCount);
    s_Events.lItemCount = lCount;
    for (int32 i = 0; i < lPrevious && g_ModLua.L; i++) {
        if (HasRef(arItems, lCount, arPrevious[i]))
            continue;
        PushItem(g_ModLua.L, arPrevious[i]);
        FireEvent("item_dropped", 1);
    }
    for (int32 i = 0; i < lCount && g_ModLua.L; i++) {
        if (HasRef(arPrevious, lPrevious, arItems[i]))
            continue;
        PushItem(g_ModLua.L, arItems[i]);
        FireEvent("item_picked_up", 1);
    }
}

static void FireDoorAction(ZGEOM *pGeom, CDoorBase *pDoor, const char *pszAction)
{
    PushDoor(g_ModLua.L, pGeom, pDoor);
    lua_pushstring(g_ModLua.L, pszAction);
    FireEvent("door_changed", 2);
}

static void PollDoors()
{
    for (int32 i = 0; i < s_Events.lDoorCount && g_ModLua.L; i++) {
        ZGEOM *pGeom = ModRefToGeom(s_Events.arDoors[i]);
        CDoorBase *pDoor = FindDoorEvent(pGeom);
        if (!pDoor)
            continue;
        const uint8 lState = DoorState(pDoor);
        const uint8 lPrevious = s_Events.alDoorStates[i];
        if (lState == lPrevious)
            continue;
        s_Events.alDoorStates[i] = lState;
        if ((lPrevious & MOD_DOOR_LOCKED) && !(lState & MOD_DOOR_LOCKED))
            FireDoorAction(pGeom, pDoor, "unlock");
        if (!(lPrevious & MOD_DOOR_OPEN) && (lState & MOD_DOOR_OPEN))
            FireDoorAction(pGeom, pDoor, "open");
        if ((lPrevious & MOD_DOOR_OPEN) && !(lState & MOD_DOOR_OPEN))
            FireDoorAction(pGeom, pDoor, "close");
        if (!(lPrevious & MOD_DOOR_LOCKED) && (lState & MOD_DOOR_LOCKED))
            FireDoorAction(pGeom, pDoor, "lock");
    }
}

void ModLuaEventsFrame()
{
    if (!g_ModLua.L || !g_pEngineData || g_pEngineData->m_LoadingGame)
        return;
    ZHM3GameData *pGame = HM3Game();
    ZHitman3 *pHitman = ModHitman();
    ZOSD *pOsd = pGame ? pGame->GetOSD() : 0;
    if (!pHitman || !pOsd)
        return;
    ZGui *pGui = pGame->GetGUI();
    ZHM3LevelControl *pLevel = pGame->GetLevelControl();
    if (!s_Events.bPrimed) {
        Prime(pHitman, pOsd, pGui, pLevel);
        s_Events.lQueueCount = 0;
        return;
    }
    FireQueue();
    if (!g_ModLua.L || !ModHitman())
        return;
    PollTension(pOsd);
    PollOutfit(pHitman);
    PollPauseMenu(pGui);
    PollObjectives(pLevel);
    PollInventory(pHitman);
    PollDoors();
}

void ModLuaEventsReset()
{
    SDL_zero(s_Events);
}
