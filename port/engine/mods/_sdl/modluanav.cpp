#include "engine/mods/_sdl/modluavalues.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/mods/_sdl/modluaswap.h"
#include "engine/collision/old/zcollisionbaseold.h"
#include "engine/collision/old/zcollisionboxold.h"
#include "engine/eventsbase/checkvisible.h"
#include "engine/zstdlib/zscriptc_messages.h"
#include "engine/pathfinder4/pf4interface.h"
#include "engine/ScriptInterfaces/moveset.h"
#include "engine/ScriptInterfaces/v3.h"
#include "external/j/jamout_hitman3/scriptc/headers/messages/perception.h"

int Zactor__Movetoposq(REF Ref, v3 pos, float speed, eMoveSet moveSetID, int moveState);

enum {
    NAV_MAX_ACTORS = 256,
    NAV_MAX_SCENE_ACTORS = 1024,
    NAV_MAX_PATH_POINTS = 2048,
    NAV_MAX_ROOMS = 16,
    NAV_WALK_STATE = 1,
    NAV_RUN_STATE = 2,
    NAV_GROUND_SHOT_MASK = 0x20
};

static ZHM3Actor *NavActor(lua_State *L, int lArg)
{
    ZGEOM *pGeom = ModRefToGeom(luaL_checkinteger(L, lArg));
    if (!pGeom || IsGeomType<ZHitman3>(pGeom) || !IsGeomType<ZHM3Actor>(pGeom))
        return 0;
    return static_cast<ZHM3Actor *>(pGeom);
}

static bool NavReady()
{
    return g_pEngineData && g_pEngineData->m_pRoot && g_pEngineData->m_pPathfinder4Data;
}

static const char *ActorStateName(ZHM3Actor *pActor)
{
    if (pActor->IsDead())
        return "dead";
    switch (pActor->GetActorState()) {
    case ZActor::ACTORSTATE_DEAD:
        return "dead";
    case ZActor::ACTORSTATE_UNCONSCIOUS:
        return "unconscious";
    case ZActor::ACTORSTATE_SLEEPING:
        return "sleeping";
    default:
        return "awake";
    }
}

static const char *TensionLevelName(float fTension)
{
    if (fTension >= 100.0f)
        return "threatening";
    if (fTension >= 60.0f)
        return "suspicious";
    if (fTension >= 30.0f)
        return "strange";
    return "neutral";
}

static const char *BehaviourName(ZHM3Actor *pActor, bool bMoving)
{
    const char *pszState = ActorStateName(pActor);
    if (SDL_strcmp(pszState, "awake") != 0)
        return pszState;
    if (pActor->IsWeaponDrawn() && pActor->m_fTension >= 60.0f)
        return "combat";
    if (pActor->IsSearching())
        return "investigating";
    if (pActor->m_fTension >= 30.0f)
        return "alerted";
    if (bMoving)
        return "moving";
    return "idle";
}

const char *ModActorBehaviour(ZHM3Actor *pActor)
{
    return BehaviourName(pActor, pActor->m_Path.GetSize() > 0);
}

static const char *ActorScriptName(REF rActor)
{
    for (int32 i = 0; i < g_ModLuaSceneScripts.lCount; i++) {
        if (g_ModLuaSceneScripts.aScripts[i].rGeom == rActor)
            return g_ModLuaSceneScripts.aScripts[i].szScriptName;
    }
    return "";
}

static int LuaAiState(lua_State *L)
{
    ZHM3Actor *pActor = NavActor(L, 1);
    if (!pActor) {
        lua_pushnil(L);
        return 1;
    }
    const bool bMoving = pActor->m_Path.GetSize() > 0;
    lua_createtable(L, 0, 16);
    SetStringField(L, "behaviour", BehaviourName(pActor, bMoving));
    SetStringField(L, "state", ActorStateName(pActor));
    SetNumberField(L, "awareness", pActor->m_fTension);
    SetStringField(L, "suspicion_level", TensionLevelName(pActor->m_fTension));
    SetBoolField(L, "sees_47", pActor->flags.bits.m_bHitmanVisible != 0);
    SetBoolField(L, "searching", pActor->IsSearching());
    SetBoolField(L, "scared", pActor->IsScared());
    SetBoolField(L, "weapon_drawn", pActor->IsWeaponDrawn());
    SetIntegerField(L, "target", static_cast<lua_Integer>(pActor->GetAimTarget()));
    SetIntegerField(L, "look_at", static_cast<lua_Integer>(pActor->m_rHeadTarget));
    SetBoolField(L, "moving", bMoving);
    SetBoolField(L, "locked", ModLuaActorLocked(pActor->GetRef()));
    SetNumberField(L, "speed", pActor->GetBoid() ? pActor->GetBoidSpeed() : 0.0f);
    SetStringField(L, "script", ActorScriptName(pActor->GetRef()));
    if (ModWorldActive()) {
        ZScriptC *script = static_cast<ZScriptC *>(pActor->FindEvent("ScriptC"));
        if (script)
            SetBoolField(L, "routine_ready", ModWorldActorIdle(script->GetRootScriptState()));
    }
    if (bMoving) {
        SetNumberField(L, "dest_x", pActor->m_vEndPos[0]);
        SetNumberField(L, "dest_y", pActor->m_vEndPos[1]);
        SetNumberField(L, "dest_z", pActor->m_vEndPos[2]);
    }
    return 1;
}

static int LuaAiCanSee(lua_State *L)
{
    ZHM3Actor *pActor = NavActor(L, 1);
    ZGEOM *pTarget = ModRefToGeom(luaL_checkinteger(L, 2));
    ZCheckVisible *pVisible = ZCheckVisible::m_pCheckVisible;
    if (!pActor || !pTarget || !pVisible) {
        lua_pushnil(L);
        return 1;
    }
    if (IsGeomType<ZHitman3>(pTarget)) {
        lua_pushboolean(L, pActor->flags.bits.m_bHitmanVisible ? 1 : 0);
        return 1;
    }
    const bool bSeeable = pVisible->FindSeeableID(pTarget) != ZCheckVisible::NOID;
    lua_pushboolean(L, bSeeable && pVisible->IsObjectVisibleToSeer(pActor, pTarget) ? 1 : 0);
    return 1;
}

static int LuaAiNoticed(lua_State *L)
{
    ZHM3Actor *pActor = NavActor(L, 1);
    const SModNotice *pNotice = pActor ? ModNoticeOf(pActor->GetRef()) : 0;
    if (pNotice)
        ModPushNotice(L, *pNotice);
    else
        lua_pushnil(L);
    return 1;
}

static int LuaAiGoTo(lua_State *L)
{
    ZHM3Actor *pActor = NavActor(L, 1);
    float vTo[3];
    ModCheckPoint(L, 2, vTo);
    const bool bRun = lua_toboolean(L, 5) != 0;
    if (!pActor || !NavReady() || pActor->IsDead() || pActor->GetActorState() != ZActor::ACTORSTATE_AWAKE ||
        !pActor->GetBoid() || ModLuaActorLocked(pActor->GetRef(), true)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const int32 lMoveSet = pActor->m_Locomotion.m_MoveSetNr;
    const eMoveSet eSet = lMoveSet >= 0 && lMoveSet < eMoveSet_eMoveSetEnd ? static_cast<eMoveSet>(lMoveSet) : eMoveSet_NORMAL;
    v3 Pos = { vTo[0], vTo[1], vTo[2] };
    const int lResult = Zactor__Movetoposq(pActor->GetRef(), Pos, 1.0f, eSet, bRun ? NAV_RUN_STATE : NAV_WALK_STATE);
    lua_pushboolean(L, lResult == ZActor::EXEEDED_MAX_LEN ? 1 : 0);
    return 1;
}

static int LuaAiStop(lua_State *L)
{
    ZHM3Actor *pActor = NavActor(L, 1);
    if (!pActor || !NavReady() || pActor->m_Path.GetSize() <= 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    pActor->CancelPathWhenPossible();
    lua_pushboolean(L, 1);
    return 1;
}

static bool ParseAlertLevel(const char *pszLevel, eInterestlevel *peLevel)
{
    if (!SDL_strcasecmp(pszLevel, "strange"))
        *peLevel = eInterestlevel_Strange;
    else if (!SDL_strcasecmp(pszLevel, "suspicious"))
        *peLevel = eInterestlevel_Suspicious;
    else if (!SDL_strcasecmp(pszLevel, "threatening"))
        *peLevel = eInterestlevel_Threatening;
    else if (!SDL_strcasecmp(pszLevel, "dangerous"))
        *peLevel = eInterestlevel_Dangerous;
    else
        return false;
    return true;
}

static int LuaAiAlert(lua_State *L)
{
    ZHM3Actor *pActor = NavActor(L, 1);
    eInterestlevel eLevel = eInterestlevel_Neutral;
    luaL_argcheck(L, ParseAlertLevel(luaL_checkstring(L, 2), &eLevel), 2, "\"strange\", \"suspicious\", \"threatening\" or \"dangerous\"");
    ZHitman3 *pHitman = ModHitman();
    if (!pActor || !pHitman || pActor->IsDead() || pActor->GetActorState() != ZActor::ACTORSTATE_AWAKE) {
        lua_pushboolean(L, 0);
        return 1;
    }
    float vHitman[3];
    float vActor[3];
    pHitman->GetWorldPosition(vHitman);
    pActor->GetWorldPosition(vActor);
    const float fDx = vHitman[0] - vActor[0];
    const float fDy = vHitman[1] - vActor[1];
    const float fDz = vHitman[2] - vActor[2];
    const float fDistance = SDL_sqrtf(fDx * fDx + fDy * fDy + fDz * fDz);
    const REF rSuit = pHitman->GetCurrentSuit() ? pHitman->GetCurrentSuit()->GetRef() : 0;
    v3 Pos = { vHitman[0], vHitman[1], vHitman[2] };
    if (eLevel <= eInterestlevel_Suspicious)
        SendPerception(pActor, ePerceptionType_HitmanVisible, fDistance, Pos, pHitman->GetRef(), eLevel, rSuit,
            g_pSysInterface->FrameTime, ePerceptionInfo_DISGUISESUSPECTED);
    else
        SendPerception(pActor, ePerceptionType_CoverBlown, fDistance, Pos, pHitman->GetRef(), eLevel, rSuit,
            g_pSysInterface->FrameTime, ePerceptionInfo_NONE);
    lua_pushboolean(L, 1);
    return 1;
}

static int LuaAiKnockOut(lua_State *L)
{
    ZHM3Actor *pActor = NavActor(L, 1);
    if (!pActor || pActor->IsDead() || pActor->GetActorState() != ZActor::ACTORSTATE_AWAKE) {
        lua_pushboolean(L, 0);
        return 1;
    }
    pActor->SendCommand(ZMSG_ActorUnconscious, 0, static_cast<ZGEOM *>(0));
    lua_pushboolean(L, 1);
    return 1;
}

static void MapNavLocation(PF4::ZInterface *pPathfinder, const float *vPos, PF4::ZLocation &Location)
{
    if (pPathfinder->MapValidLocation(vPos, Location))
        return;
    pPathfinder->MapLocation(vPos, Location);
    pPathfinder->MapInside(Location, Location, true);
}

static float s_avPathPoints[NAV_MAX_PATH_POINTS][3];

namespace {
struct NavBlock {
    PF4::ZDynamicObstacle *shape;
    PF4::ZInterface *mesh;
    lua_Integer id;
    char owner[64];
};
NavBlock blocks[128];
// Affect searches without overwriting links changed by mission scripts.
// Sorted by priority then registration. A later rule only replaces selected bits.
struct LinkGate {
    float lo[3], hi[3];
    unsigned mask;
    bool open;
    double priority;
    lua_Integer id;
    char owner[64];
};
LinkGate gates[128];
int gateCount;
void EraseGate(int index)
{
    --gateCount;
    for (int i = index; i < gateCount; ++i)
        gates[i] = gates[i + 1];
}
lua_Integer nextBlock;
void RemoveBlock(NavBlock &slot)
{
    if (NavReady() && slot.mesh == g_pEngineData->m_pPathfinder4Data)
        slot.mesh->RemoveObstacle(slot.shape);
    delete slot.shape;
    slot = {};
}
}
void ModLuaReleaseObstacles(const char *owner, bool swap)
{
    for (int i = gateCount - 1; i >= 0; i--) {
        auto &slot = gates[i];
        if (swap)
            SwapLuaOwner(slot.owner, sizeof(slot.owner), owner);
        else if (!owner || !SDL_strcmp(slot.owner, owner))
            EraseGate(i);
    }
    for (auto &slot : blocks) {
        if (!slot.shape)
            continue;
        if (swap)
            SwapLuaOwner(slot.owner, sizeof(slot.owner), owner);
        else if (!owner || !SDL_strcmp(slot.owner, owner))
            RemoveBlock(slot);
    }
}
namespace PF4RunTime {
unsigned ModLinkMask(unsigned current, float x, float y, float z)
{
    for (int i = 0; i < gateCount; i++) {
        const LinkGate &g = gates[i];
        if (x >= g.lo[0] && y >= g.lo[1] && z >= g.lo[2] && x <= g.hi[0] && y <= g.hi[1] && z <= g.hi[2])
            current = g.open ? (current | g.mask) : (current & ~g.mask);
    }
    return current;
}
}

static int LuaNavGate(lua_State *L)
{
    auto id = luaL_optinteger(L, 1, 0);
    if (id) {
        for (int i = 0; i < gateCount; i++)
            if (gates[i].id == id) {
                EraseGate(i);
                lua_pushboolean(L, true);
                return 1;
            }
        return 0;
    }
    LinkGate gate = {};
    ModCheckPoint(L, 2, gate.lo);
    ModCheckPoint(L, 5, gate.hi);
    for (int i = 0; i < 3; i++)
        luaL_argcheck(L, gate.lo[i] <= gate.hi[i], 2, "expected ordered bounds");
    luaL_checktype(L, 8, LUA_TBOOLEAN);
    gate.open = lua_toboolean(L, 8);
    auto mask = luaL_optinteger(L, 9, 0xffffffff);
    luaL_argcheck(L, mask > 0 && mask <= 0xffffffff, 9, "expected nonzero 32-bit mask");
    gate.mask = static_cast<unsigned>(mask);
    gate.priority = ModOptFinite(L, 10, 0);
    if (!NavReady() || gateCount == int(SDL_arraysize(gates)))
        return 0;
    gate.id = ++nextBlock;
    SDL_strlcpy(gate.owner, g_ModLua.szCurrentModId, sizeof(gate.owner));
    int pos = gateCount++;
    while (pos && gates[pos - 1].priority > gate.priority) {
        gates[pos] = gates[pos - 1];
        --pos;
    }
    gates[pos] = gate;
    lua_pushinteger(L, gate.id);
    return 1;
}

static int LuaNavBlock(lua_State *L)
{
    const auto id = luaL_optinteger(L, 1, 0);
    NavBlock *slot = nullptr;
    for (auto &entry : blocks)
        if (entry.id == id) {
            slot = &entry;
            break;
        }
    if (!slot)
        return 0;
    if (id && lua_isnoneornil(L, 2)) {
        RemoveBlock(*slot);
        lua_pushboolean(L, true);
        return 1;
    }
    float p[3];
    ModCheckPoint(L, 2, p);
    float radius = static_cast<float>(ModOptFinite(L, 5, 0));
    luaL_argcheck(L, id || (radius > 0 && radius < 1e10f), 5, "expected positive obstacle size");
    if (!NavReady())
        return 0;
    auto mesh = g_pEngineData->m_pPathfinder4Data;
    PF4::ZLocation location;
    if (!mesh->MapValidLocation(p, location) || location.Component() < 0)
        return 0;
    if (!id) {
        const float extents[] = { radius, radius, radius };
        slot->shape = new PF4::ZDynamicObstacle(extents, 1);
        slot->shape->m_Dir[0] = 1;
        slot->shape->m_Dir[1] = 0;
        slot->mesh = mesh;
        slot->id = ++nextBlock;
        SDL_strlcpy(slot->owner, g_ModLua.szCurrentModId, sizeof(slot->owner));
        mesh->AddObstacle(slot->shape, location);
    } else if (slot->mesh == mesh)
        mesh->MoveObstacle(slot->shape, location);
    else
        return 0;
    lua_pushinteger(L, slot->id);
    return 1;
}

static int LuaWorldPath(lua_State *L)
{
    float vFrom[3];
    float vTo[3];
    ModCheckPoint(L, 1, vFrom);
    ModCheckPoint(L, 4, vTo);
    if (!NavReady()) {
        lua_pushnil(L);
        return 1;
    }
    PF4::ZInterface *pPathfinder = g_pEngineData->m_pPathfinder4Data;
    PF4::ZLocation From;
    PF4::ZLocation To;
    MapNavLocation(pPathfinder, vFrom, From);
    MapNavLocation(pPathfinder, vTo, To);
    if (From.Graph() == -1 || To.Graph() == -1) {
        lua_pushnil(L);
        return 1;
    }
    PF4::ZPath Path;
    PF4::ZPathRequest Request;
    Request.m_Source = &From;
    Request.m_Dest = &To;
    Request.m_Path = &Path;
    Request.m_IgnoreReservation = true;
    if (!lua_isnoneornil(L, 7)) {
        luaL_checktype(L, 7, LUA_TTABLE);
        lua_getfield(L, 7, "keymask");
        Request.m_ActorKeymask = static_cast<unsigned>(luaL_optinteger(L, -1, 0xffffffff));
        lua_getfield(L, 7, "respect_reservations");
        Request.m_IgnoreReservation = !lua_toboolean(L, -1);
        lua_getfield(L, 7, "stopping_distance");
        Request.m_StoppingDistance = static_cast<float>(ModOptFinite(L, -1, 0));
        luaL_argcheck(L, Request.m_StoppingDistance >= 0, 7, "negative stopping distance");
        lua_pop(L, 3);
    }
    const bool bFound = pPathfinder->FindPath(&Request);
    if (!bFound || !Path.GetBuffer() || Path.GetSize() <= 0) {
        pPathfinder->FreePath(&Path);
        lua_pushnil(L);
        return 1;
    }
    Path.SetPathfinderData(pPathfinder);
    const int lCount = SDL_min(Path.GetSize(), static_cast<int>(NAV_MAX_PATH_POINTS));
    for (int i = 0; i < lCount; i++)
        Path.GetPosition(i, s_avPathPoints[i]);
    const float fCost = Path.GetCost();
    pPathfinder->FreePath(&Path);
    lua_createtable(L, lCount, 0);
    for (int i = 0; i < lCount; i++) {
        lua_createtable(L, 0, 3);
        SetNumberField(L, "x", s_avPathPoints[i][0]);
        SetNumberField(L, "y", s_avPathPoints[i][1]);
        SetNumberField(L, "z", s_avPathPoints[i][2]);
        lua_rawseti(L, -2, i + 1);
    }
    lua_pushnumber(L, fCost);
    return 2;
}

void PushRoom(lua_State *L, ZROOM *pRoom, const SModWorldZone *pZone)
{
    float vCen[3] = { pRoom->m_vGeometryCen[0], pRoom->m_vGeometryCen[1], pRoom->m_vGeometryCen[2] };
    float vHalf[3];
    const char *name = pRoom->m_pBaseGeom && pRoom->m_pBaseGeom->m_Name ? pRoom->m_pBaseGeom->m_Name : "";
    if (pZone) {
        name = pZone->name;
        for (int i = 0; i < 3; ++i) {
            vCen[i] = (pZone->bounds[i] + pZone->bounds[i + 3]) * 0.5f;
            vHalf[i] = (pZone->bounds[i + 3] - pZone->bounds[i]) * 0.5f;
        }
    } else {
        pRoom->GetRootPoint(vCen);
        for (int i = 0; i < 3; ++i)
            vHalf[i] = pRoom->m_vGeometrySize[i];
    }
    lua_createtable(L, 0, 5);
    SetIntegerField(L, "ref", static_cast<lua_Integer>(pRoom->GetRef()));
    SetStringField(L, "name", name);
    SetBoolField(L, "outside", pRoom->IsOutside());
    SetIntegerField(L, "openings", pRoom->m_lNrExits);
    lua_createtable(L, 0, 6);
    SetNumberField(L, "x", vCen[0]);
    SetNumberField(L, "y", vCen[1]);
    SetNumberField(L, "z", vCen[2]);
    SetNumberField(L, "hx", vHalf[0]);
    SetNumberField(L, "hy", vHalf[1]);
    SetNumberField(L, "hz", vHalf[2]);
    lua_setfield(L, -2, "bounds");
}

static int LuaWorldRooms(lua_State *L)
{
    lua_newtable(L);
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return 1;
    int lIndex = 1;
    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase; g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pGeom = pBase->m_pExtraGeom;
        if (!pGeom || !IsGeomType<ZROOM>(pGeom) || IsGeomType<ZBackdrop>(pGeom))
            continue;
        PushRoom(L, static_cast<ZROOM *>(pGeom));
        lua_rawseti(L, -2, lIndex++);
    }
    return 1;
}

static int LuaWorldRoomAt(lua_State *L)
{
    float vPos[3];
    ModCheckPoint(L, 1, vPos);
    if (!g_pEngineData || !g_pEngineData->m_pRoot || !ZCollisionBase::s_pCollisionBase) {
        lua_pushnil(L);
        return 1;
    }
    float mIdentity[9];
    mreset(mIdentity);
    float vSize[3] = { 1.0f, 1.0f, 1.0f };
    ZROOM *apRooms[NAV_MAX_ROOMS];
    const uint32 lRooms = ZCollisionBase::s_pCollisionBase->GetInnerRoomsLst(apRooms, apRooms + NAV_MAX_ROOMS, mIdentity, vPos, vSize, false);
    if (!lRooms || !apRooms[0]) {
        lua_pushnil(L);
        return 1;
    }
    PushRoom(L, apRooms[0], ModWorldZoneAt(vPos));
    return 1;
}

static int LuaWorldGroundHeight(lua_State *L)
{
    const float fX = static_cast<float>(ModCheckFinite(L, 1));
    const float fZ = static_cast<float>(ModCheckFinite(L, 2));
    const float fFrom = static_cast<float>(ModOptFinite(L, 3, 100000.0));
    if (!g_pEngineData || !g_pEngineData->m_pRoot || !ZCollisionBase::s_pCollisionBase) {
        lua_pushnil(L);
        return 1;
    }
    float vStart[3] = { fX, fFrom, fZ };
    float vRay[3] = { 0.0f, -(fFrom + 100000.0f), 0.0f };
    SExtendedImpactInfo Impact;
    Impact.Reset();
    if (!ZCollisionBase::s_pCollisionBase->CalcLineColi(&Impact, GT_StdObjs, vStart, vRay, true, NAV_GROUND_SHOT_MASK, true, false)) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushnumber(L, Impact.vPosition[1]);
    lua_pushinteger(L, static_cast<lua_Integer>(Impact.pBaseGeom ? ZGeomBuffer::m_Instance->GeomPtrToRef(Impact.pBaseGeom) : 0));
    return 2;
}

// The people of the scene without 47. Scripts ask about many places a frame, and a
// large scene takes a while to walk through, so that happens once a frame.
static int32 FrameActors(const REF **ppActors)
{
    static REF s_arActors[NAV_MAX_SCENE_ACTORS];
    static int32 s_lCount;
    static uint32 s_lFrame;
    static const ZGROUP *s_pRoot;
    *ppActors = s_arActors;
    const ZGROUP *pRoot = g_pEngineData ? g_pEngineData->m_pRoot : 0;
    const uint32 lFrame = g_pSysInterface ? g_pSysInterface->m_lFrameCount : 0;
    if (pRoot && pRoot == s_pRoot && s_lFrame == lFrame)
        return s_lCount;
    s_pRoot = pRoot;
    s_lFrame = lFrame;
    s_lCount = 0;
    for (const ZBaseGeom *pBase = pRoot ? pRoot->m_pBaseGeom : 0; pBase && s_lCount < NAV_MAX_SCENE_ACTORS; pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pGeom = pBase->m_pExtraGeom;
        if (pGeom && !IsGeomType<ZHitman3>(pGeom) && IsGeomType<ZHM3Actor>(pGeom))
            s_arActors[s_lCount++] = pGeom->GetRef();
    }
    return s_lCount;
}

static int LuaWorldActorsNear(lua_State *L)
{
    float vPos[3];
    ModCheckPoint(L, 1, vPos);
    const float fRadius = static_cast<float>(ModCheckFinite(L, 4));
    REF arActors[NAV_MAX_ACTORS];
    float afDist[NAV_MAX_ACTORS];
    int32 lCount = 0;
    const REF *pActors;
    const int32 lActors = FrameActors(&pActors);
    for (int32 i = 0; i < lActors && lCount < NAV_MAX_ACTORS; i++) {
        ZGEOM *pGeom = ModRefToGeom(pActors[i]);
        if (!pGeom)
            continue;
        float vActor[3] = { 0.0f, 0.0f, 0.0f };
        pGeom->GetRootPoint(vActor);
        const float fDx = vActor[0] - vPos[0];
        const float fDy = vActor[1] - vPos[1];
        const float fDz = vActor[2] - vPos[2];
        const float fDist = SDL_sqrtf(fDx * fDx + fDy * fDy + fDz * fDz);
        if (fDist > fRadius)
            continue;
        int32 lSlot = lCount++;
        while (lSlot > 0 && afDist[lSlot - 1] > fDist) {
            afDist[lSlot] = afDist[lSlot - 1];
            arActors[lSlot] = arActors[lSlot - 1];
            lSlot--;
        }
        afDist[lSlot] = fDist;
        arActors[lSlot] = pActors[i];
    }
    lua_createtable(L, lCount, 0);
    for (int32 i = 0; i < lCount; i++) {
        lua_pushinteger(L, static_cast<lua_Integer>(arActors[i]));
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

static const luaL_Reg s_aNavAiFunctions[] = OBM_REG_s_aNavAiFunctions;

static const luaL_Reg s_aNavWorldFunctions[] = OBM_REG_s_aNavWorldFunctions;

void ModLuaRegisterNav(lua_State *L)
{
    ModLuaAddNamespace(L, "ai", s_aNavAiFunctions);
    ModLuaAddNamespace(L, "world", s_aNavWorldFunctions);
}
