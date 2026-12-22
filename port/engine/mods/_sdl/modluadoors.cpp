#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modhooks.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/enginedata/listuser.h"
#include "engine/geomsextend/zfactoryproducer.h"
#include "engine/geomsbase/zlist.h"
#include "hitman3/background/hitmanguide.h"
#include "hitman3/hitman3/_sdl/reprisaloptionssdl.h"
#include "engine/eventsbase/action.h"
#include "engine/system/sysinterface.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "engine/enginedata/eventbuffer.h"

// --- Interactive World Objects: Doors, Security Cameras & Alarms ---

// The opening between two rooms that a door stands in.
struct WorldOpening {
    ZROOM *room;
    uint32 index;
};

static const uint32 NO_OPENING = 0xffffffff;

// Keep the native door state machine, prompts, operator checks and input.
// The level script translates its mesh batches from m_fPercentOpen. The
// handle stays outside the rooms, so it looks its opening up by position.
class WorldSlidingDoor : public CDoor {
public:
    WorldSlidingDoor() : m_pNext(s_pFirst), m_fOpen(0)
    {
        s_pFirst = this;
        m_Opening.room = 0;
        m_Opening.index = NO_OPENING;
        m_bNotifyGate = false;
        m_nReferenceAxis = 2;
        m_eDoorType = DT_NORMAL;
        m_eOpenDirection = _IN;
        m_eLockPickable = IMPOSSIBLE;
        m_eShotResponse = NOTHING;
        m_ePenetrableBy = PNOTHING;
        flags.m_bHideAction = false;
        flags.m_bKeyHole = false;
        flags.m_bAutoClose = false;
        flags.m_bIgnoreBlockingObject = true;
        m_fNormalOpenTime = m_fOpenTime = .5f;
        m_fSlowOpenTime = .75f;
        m_lOpenedDirection = 1;
    }

    ~WorldSlidingDoor() override
    {
        for (WorldSlidingDoor **ppDoor = &s_pFirst; *ppDoor; ppDoor = &(*ppDoor)->m_pNext) {
            if (*ppDoor == this) {
                *ppDoor = m_pNext;
                break;
            }
        }
    }

    void CreateAnimations(EDoorType) override {}

    void FindGates() override
    {
        m_ExitIndices = 0xffff;
        m_Opening.room = 0;
        m_Opening.index = NO_OPENING;
        V3 vCentre = { 0.0f, 0.0f, 0.0f }; // GetRootPoint moves this point of the door's own space
        GetBaseGeom().GetRootPoint(vCentre);
        // Half the thickest wall that an opening can cross.
        float fBest = 45.0f;
        for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase;
            g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
            if (!IsGeomType<ZROOM>(pBase))
                continue;
            ZROOM *pRoom = static_cast<ZROOM *>(pBase->m_pExtraGeom);
            for (uint32 i = 0; i < pRoom->m_lNrExits; ++i) {
                const ZROOM::ZExit &Exit = pRoom->m_pExits[i];
                if (!(Exit.m_lControl & ZROOM::ZExit::EXIT_CONNECTED))
                    continue;
                float fAcross = 0.0f;
                bool bInside = true;
                for (int32 k = 0; k < 3; ++k) {
                    const float fLow = SDL_min(Exit.p1[k], Exit.p3[k]), fHigh = SDL_max(Exit.p1[k], Exit.p3[k]);
                    if (fHigh - fLow < 0.1f)
                        fAcross = SDL_fabsf(vCentre[k] - fLow);
                    else if (vCentre[k] < fLow || vCentre[k] > fHigh)
                        bInside = false;
                }
                if (bInside && fAcross < fBest) {
                    fBest = fAcross;
                    m_Opening.room = pRoom;
                    m_Opening.index = i;
                }
            }
        }
    }

    // Closing the last leaf hides the room behind an opaque door and keeps
    // its sounds in. Panels that leave a gap only change the sound.
    void AdjustOpenness(float fPercent, float fInsulation) override
    {
        m_fOpen = SDL_fabsf(fPercent);
        if (!m_Opening.room || !g_pSysInterface->m_pSoundDll)
            return;
        float fOpen = 0.0f;
        for (const WorldSlidingDoor *pDoor = s_pFirst; pDoor; pDoor = pDoor->m_pNext) {
            if (pDoor->m_Opening.room == m_Opening.room && pDoor->m_Opening.index == m_Opening.index)
                fOpen = SDL_max(fOpen, pDoor->m_fOpen);
        }
        ZROOM::ZExit &Exit = m_Opening.room->m_pExits[m_Opening.index];
        ZROOM::ZExit &Other = Exit.m_pNeighbor->m_pExits[Exit.m_lNeighborExitIndex];
        const bool bHide = Exit.m_lType && fOpen < 0.001f;
        ZROOM::ZExit *pSides[] = { &Exit, &Other };
        for (ZROOM::ZExit *pSide : pSides) {
            if (bHide)
                pSide->m_lControl |= ZROOM::ZExit::EXIT_CLOSED;
            else
                pSide->m_lControl &= ~ZROOM::ZExit::EXIT_CLOSED;
        }
        if (fInsulation < 1.0f)
            fOpen = 1.0f - fInsulation + fOpen * fInsulation;
        g_pSysInterface->m_pSoundDll->AdjustExit(m_Opening.room, m_Opening.index, fOpen);
    }

    static void Forget()
    {
        s_pFirst = 0;
    }

    WorldOpening m_Opening;

private:
    static WorldSlidingDoor *s_pFirst;
    WorldSlidingDoor *m_pNext;
    float m_fOpen;
};

WorldSlidingDoor *WorldSlidingDoor::s_pFirst;

void ModWorldForgetDoors()
{
    WorldSlidingDoor::Forget();
}

static ZROUTCLASSINFO s_SlidingDoorClass("ZGEOM_WorldSlidingDoor", sizeof(WorldSlidingDoor), 0,
    "WorldSlidingDoor", "ZGEOM", 0, 0x480 | ZEventBase::ROUTCASE_Command, 0);
static ZFactoryProducer<WorldSlidingDoor> s_SlidingDoorProducer("ZGEOM_WorldSlidingDoor", s_SlidingDoorClass);
// A saved game asks for the event by its name alone.
static ZFactoryProducer<WorldSlidingDoor> s_SavedSlidingDoorProducer("WorldSlidingDoor", s_SlidingDoorClass);

// Keep the interaction box fixed. The native door controller owns the
// swing animations for the visible and collision batches of both leaves.
class WorldSwingDoor : public WorldSlidingDoor {
public:
    WorldSwingDoor() : scripted(false) { m_eOpenDirection = AWAY; }

    void CreateAnimations(EDoorType) override
    {
        const char *name = BaseGeomName(GetBaseGeom().m_pBaseGeom);
        if (!name || SDL_strlen(name) != 37 || SDL_strncmp(name, "Door_", 5) != 0)
            return;
        char prefix[40];
        SDL_snprintf(prefix, sizeof(prefix), "Leaf_%s_", name + 5);
        const size_t length = SDL_strlen(prefix);
        for (const ZBaseGeom *part = g_pEngineData->m_pRoot->m_pBaseGeom; part;
            g_pEngineData->m_pRoot->RecurGetNext(&part)) {
            if (part->m_Name && part->m_pExtraGeom && SDL_strncmp(part->m_Name, prefix, length) == 0)
                AddDoorPart(DT_NORMAL, part->m_pExtraGeom->GetRef());
        }
    }

    bool scripted;
};

static ZROUTCLASSINFO s_SwingDoorClass("ZGEOM_WorldSwingDoor", sizeof(WorldSwingDoor), 0,
    "WorldSwingDoor", "ZGEOM", 0, 0x480 | ZEventBase::ROUTCASE_Command, 0);
static ZFactoryProducer<WorldSwingDoor> s_SwingDoorProducer("ZGEOM_WorldSwingDoor", s_SwingDoorClass);
static ZFactoryProducer<WorldSwingDoor> s_SavedSwingDoorProducer("WorldSwingDoor", s_SwingDoorClass);

CDoorBase *FindDoorEvent(ZGEOM *pG)
{
    if (!pG)
        return 0;
    if (ZEventBase *pEvent = pG->FindEvent("WorldSlidingDoor"))
        return static_cast<WorldSlidingDoor *>(pEvent);
    if (ZEventBase *pEvent = pG->FindEvent("WorldSwingDoor"))
        return static_cast<WorldSwingDoor *>(pEvent);
    if (ZEventBase *pEvent = pG->FindEvent("SingleDoor"))
        return static_cast<CDoor *>(pEvent);
    if (ZEventBase *pEvent = pG->FindEvent("MultiDoor"))
        return static_cast<CMultiDoor *>(pEvent);
    return 0;
}

ZSecurityCamera *FindCameraEvent(ZGEOM *pG)
{
    if (!pG)
        return 0;
    if (ZEventBase *pEv = pG->FindEvent("ZSecurityCamera"))
        return static_cast<ZSecurityCamera *>(pEv);
    if (ZEventBase *pEv = pG->FindEvent("SecurityCamera"))
        return static_cast<ZSecurityCamera *>(pEv);
    return 0;
}

void PushDoor(lua_State *L, ZGEOM *pG, CDoorBase *pDoor)
{
    float vP[3] = { 0, 0, 0 };
    pG->GetRootPoint(vP);
    lua_createtable(L, 0, 8);
    lua_pushinteger(L, static_cast<lua_Integer>(pG->GetRef()));
    lua_setfield(L, -2, "ref");
    lua_pushstring(L, pG->m_pBaseGeom->Name() ? pG->m_pBaseGeom->Name() : "Door");
    lua_setfield(L, -2, "name");
    lua_pushnumber(L, vP[0]);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, vP[1]);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, vP[2]);
    lua_setfield(L, -2, "z");
    lua_pushboolean(L, pDoor->IsLocked() ? 1 : 0);
    lua_setfield(L, -2, "locked");
    lua_pushboolean(L, SDL_fabsf(pDoor->m_fPercentOpen) >= 0.999f);
    lua_setfield(L, -2, "open");
    lua_pushnumber(L, pDoor->m_fPercentOpen);
    lua_setfield(L, -2, "openness");
    lua_pushboolean(L, pDoor->m_eDoorState == DSOPENING);
    lua_setfield(L, -2, "opening");
    lua_pushboolean(L, pG->FindEvent("WorldSwingDoor") || pG->FindEvent("WorldSlidingDoor"));
    lua_setfield(L, -2, "npc_path");
}

static void SetDoorLocked(ZGEOM *geom, CDoorBase *door, bool locked)
{
    if (locked)
        door->Lock();
    else
        door->Unlock();
    // A mod panel has no key or lockpick action. Let the linked switch
    // be the primary action until the panel can actually be operated.
    WorldSwingDoor *swing = static_cast<WorldSwingDoor *>(geom->FindEvent("WorldSwingDoor"));
    if ((swing || geom->FindEvent("WorldSlidingDoor")) && door->m_pAction) {
        if (locked || (swing && swing->scripted))
            door->m_pAction->Hide();
        else
            door->m_pAction->Show();
    }
}

static int BindWorldDoor(lua_State *L, bool swing)
{
    ZGEOM *geom = ModRefToGeom(luaL_checkinteger(L, 1));
    if (!ModWorldActive() || !geom || !IsGeomType<ZBoxPrimitive>(geom) ||
        SDL_strncmp(BaseGeomName(geom->m_pBaseGeom), "Door_", 5) != 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    CDoorBase *door = FindDoorEvent(geom);
    if (!door) {
        if (swing) {
            WorldSwingDoor *panel = static_cast<WorldSwingDoor *>(geom->AddEvent("ZGEOM_WorldSwingDoor"));
            if (panel) {
                panel->scripted = lua_toboolean(L, 4) != 0;
                if (panel->scripted && panel->m_pAction)
                    panel->m_pAction->Hide();
            }
            door = panel;
        } else {
            door = static_cast<WorldSlidingDoor *>(geom->AddEvent("ZGEOM_WorldSlidingDoor"));
        }
        if (door) {
            if (lua_toboolean(L, 2))
                SetDoorLocked(geom, door, true);
            if (lua_toboolean(L, 3)) {
                door->m_eDoorState = DSOPEN;
                door->SetPercentOpen(1);
                // It closed its opening when it was added.
                door->AdjustOpenness(1, door->m_fSoundInsulation);
            }
        }
    }
    // Not part of a saved door, so set it on rebinding too.
    if (swing && lua_isnumber(L, 5)) {
        if (WorldSwingDoor *panel = static_cast<WorldSwingDoor *>(geom->FindEvent("WorldSwingDoor"))) {
            const lua_Integer side = lua_tointeger(L, 5);
            panel->m_eOpenDirection = !side ? AWAY : side > 0 ? _IN
                                                              : _OUT;
        }
    }
    lua_pushboolean(L, door != 0);
    return 1;
}

static int LuaWorldBindSlidingDoor(lua_State *L) { return BindWorldDoor(L, false); }
static int LuaWorldBindHingedDoor(lua_State *L) { return BindWorldDoor(L, true); }

// Blender rooms are permission volumes inside a single engine room.
// Feed the resolved outfit check into the shared perception scripts.
static int LuaWorldSetTrespassing(lua_State *L)
{
    ZHitman3 *player = ModWorldActive() ? ModHitman() : 0;
    if (player) {
        const bool trespassing = lua_toboolean(L, 1) != 0;
        if (trespassing)
            player->OnEnterCustomSecurityZone(eZoneMegaForbidden, 0);
        else if (player->GetCurrentZone() == eZoneMegaForbidden)
            player->OnLeaveCustomSecurityZone(eZoneMegaForbidden, 0);
    }
    lua_pushboolean(L, player != 0);
    return 1;
}

static int LuaWorldDoor(lua_State *L)
{
    ZGEOM *pG = ModRefToGeom(luaL_checkinteger(L, 1));
    CDoorBase *pDoor = FindDoorEvent(pG);
    if (!pDoor)
        return 0;
    PushDoor(L, pG, pDoor);
    return 1;
}

static int LuaWorldDoors(lua_State *L)
{
    lua_newtable(L);
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return 1;
    int lIdx = 1;
    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase;
        g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pG = pBase->m_pExtraGeom;
        CDoorBase *pDoor = FindDoorEvent(pG);
        if (!pDoor)
            continue;
        PushDoor(L, pG, pDoor);
        lua_rawseti(L, -2, lIdx++);
    }
    return 1;
}

static int LuaWorldSetDoor(lua_State *L)
{
    ZGEOM *pG = ModRefToGeom(luaL_checkinteger(L, 1));
    const char *pszAct = luaL_checkstring(L, 2);
    CDoorBase *pDoor = FindDoorEvent(pG);
    if (!pDoor) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (SDL_strcasecmp(pszAct, "open") == 0) {
        ZGEOM *pOperator = lua_isnoneornil(L, 3) ? ModHitman() : ModRefToGeom(luaL_checkinteger(L, 3));
        if (!pOperator) {
            lua_pushboolean(L, 0);
            return 1;
        }
        SetDoorLocked(pG, pDoor, false);
        lua_pushboolean(L, pDoor->RequestOpen(pOperator));
        return 1;
    } else if (SDL_strcasecmp(pszAct, "close") == 0) {
        pDoor->Close();
    } else if (SDL_strcasecmp(pszAct, "lock") == 0) {
        pDoor->Close();
        SetDoorLocked(pG, pDoor, true);
    } else if (SDL_strcasecmp(pszAct, "unlock") == 0) {
        SetDoorLocked(pG, pDoor, false);
    } else {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int LuaWorldCameras(lua_State *L)
{
    lua_newtable(L);
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return 1;
    int lIdx = 1;
    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase;
        g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pG = pBase->m_pExtraGeom;
        ZSecurityCamera *pCam = FindCameraEvent(pG);
        if (!pCam)
            continue;
        float vP[3] = { 0, 0, 0 };
        pG->GetRootPoint(vP);
        lua_createtable(L, 0, 7);
        lua_pushinteger(L, static_cast<lua_Integer>(pG->GetRef()));
        lua_setfield(L, -2, "ref");
        lua_pushstring(L, pBase->Name() ? pBase->Name() : "Camera");
        lua_setfield(L, -2, "name");
        lua_pushnumber(L, vP[0]);
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, vP[1]);
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, vP[2]);
        lua_setfield(L, -2, "z");
        lua_pushboolean(L, pCam->m_eCurrentState != CS_OFFLINE ? 1 : 0);
        lua_setfield(L, -2, "online");
        lua_pushnumber(L, pCam->m_fRange);
        lua_setfield(L, -2, "range");
        lua_rawseti(L, -2, lIdx++);
    }
    return 1;
}

static int LuaWorldSetCameraDisabled(lua_State *L)
{
    ZGEOM *pG = ModRefToGeom(luaL_checkinteger(L, 1));
    bool bDisable = lua_toboolean(L, 2) != 0;
    ZSecurityCamera *pCam = FindCameraEvent(pG);
    if (!pCam) {
        lua_pushboolean(L, 0);
        return 1;
    }
    pCam->Command(bDisable ? pCam->m_msgDeactivate : pCam->m_msgActivate, 0);
    if (bDisable)
        pCam->m_eCurrentState = CS_OFFLINE;
    lua_pushboolean(L, 1);
    return 1;
}

static int LuaWorldTriggerAlarm(lua_State *L)
{
    bool bOn = lua_toboolean(L, 1) != 0;
    ZMSG lMsg = ScriptEngine::GetRegisterZMessageID(bOn ? "FireAlarmOn" : "FireAlarmOff");
    int32 lSent = 0;
    if (lMsg && g_pEngineData && g_pEngineData->m_pRoot) {
        for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase;
            g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
            ZGEOM *pG = pBase->m_pExtraGeom;
            if (!pG || !pBase->Name())
                continue;
            if (SDL_strcasestr(pBase->Name(), "alarm") || SDL_strcasestr(pBase->Name(), "siren")) {
                ScriptEngine::SendCommand(pG->GetRef(), lMsg, 0, 0);
                lSent++;
            }
        }
    }
    lua_pushinteger(L, lSent);
    return 1;
}

static const luaL_Reg doors[] = OBM_REG_doors;

void ModLuaRegisterDoors(lua_State *L)
{
    ModLuaAddNamespace(L, "world", doors);
}
