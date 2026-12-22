// obm.dev.view: rooms, their openings, the navigation mesh, what people are
// doing and what they see, drawn over the running game. All of it is read from the engine's own
// data, so it shows a campaign mission as well as a standalone level.

#include "engine/mods/_sdl/modluavalues.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/debug/_sdl/debugserversdl.h"
#include "engine/eventsbase/_sdl/sightsdl.h"
#include "engine/pathfinder4/pf4runtime.h"

namespace {
const uint32 VIEW_ROOM = 0x4fa8ff;
const uint32 VIEW_ROOM_CURRENT = 0xffffff;
const uint32 VIEW_OPENING = 0xffd23c;
const uint32 VIEW_CLOSED = 0xff4040;
const uint32 VIEW_NAV = 0x35c46a;
const uint32 VIEW_ISLAND = 0xff5a3c;
const uint32 VIEW_PATH = 0xff7be0;
const uint32 VIEW_SIGHT = 0x9fd8ff;
const uint32 VIEW_STRANGE = 0xffd23c;
const uint32 VIEW_SUSPICIOUS = 0xff8a2a;
const uint32 VIEW_THREATENING = 0xff3030;
const float VIEW_RANGE = 3000.0f;
const float VIEW_LABEL_RANGE = 2500.0f;
const float VIEW_ROOM_LABEL_RANGE = 250.0f;
// How long a person who has calmed down keeps the label, and the tension each
// interest level brings (ZHM3Actor::SetTension).
const float NOTICE_SECONDS = 15.0f;
const float NOTICE_TENSION[] = { 0.0f, 0.0f, 30.0f, 60.0f, 100.0f, 100.0f };
// Lines on a surface need some room to win the depth test.
const float VIEW_LIFT = 4.0f;
const float VIEW_INSET = 3.0f;

struct SView {
    bool bRooms;
    bool bOpenings;
    bool bNav;
    bool bPeople;
    bool bSight;
    bool bXray;
    float fRange;
    bool Any() const { return bRooms || bOpenings || bNav || bPeople || bSight; }
};
SView s_View = { false, false, false, false, false, false, VIEW_RANGE };

struct SField {
    const char *pszName;
    bool SView::*pValue;
};
const SField s_aFields[] = { { "rooms", &SView::bRooms }, { "openings", &SView::bOpenings }, { "nav", &SView::bNav },
    { "people", &SView::bPeople }, { "sight", &SView::bSight }, { "xray", &SView::bXray } };

// The navigation cells people can walk to from where 47 is.
struct SReach {
    const PF4RunTime::ZData *pData;
    uint32 lFrame;
    ImVector<bool> aCells;
} s_Reach;

void Line(const float *a, const float *b, uint32 lRgb, float fAlpha = 1.0f)
{
    ModDraw3DLine(a[0], a[1], a[2], b[0], b[1], b[2], lRgb, fAlpha, s_View.bXray);
}

// GetRootPoint moves a point of the object's own space to the level's.
void Place(const ZGEOM *pGeom, V3 &vPos)
{
    vreset(vPos);
    pGeom->GetRootPoint(vPos);
}

float Distance(const float *a, const float *b)
{
    const float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
    return SDL_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

float BoxDistance(const float *vPos, const float *pBounds)
{
    float vNear[3];
    for (int i = 0; i < 3; i++)
        vNear[i] = SDL_clamp(vPos[i], pBounds[i], pBounds[i + 3]);
    return Distance(vPos, vNear);
}

template <typename Visit> void EachGeom(Visit visit)
{
    if (!g_pEngineData || !g_pEngineData->m_pRoot)
        return;
    ZGEOM *pRoot = g_pEngineData->m_pRoot;
    for (const ZBaseGeom *pBase = pRoot->m_pBaseGeom; pBase; pRoot->RecurGetNext(&pBase))
        if (pBase->m_pExtraGeom)
            visit(pBase->m_pExtraGeom);
}

// Calls visit(name, bounds) for every room volume. A standalone level's
// volumes, which can also be areas of a room, stand in for its rooms.
template <typename Visit> void EachRoom(Visit visit)
{
    size_t lZones = 0;
    const SModWorldZone *pZones = ModWorldZones(&lZones);
    for (size_t i = 0; i < lZones; i++)
        visit(pZones[i].name, pZones[i].bounds);
    if (lZones)
        return;
    EachGeom([&](ZGEOM *pGeom) {
        if (!IsGeomType<ZROOM>(pGeom) || IsGeomType<ZBackdrop>(pGeom) || pGeom == g_pEngineData->m_pRoot)
            return;
        ZROOM *pRoom = static_cast<ZROOM *>(pGeom);
        // The pages of the pause map.
        if (pRoom->NotInRoomTree())
            return;
        float vCen[3] = { pRoom->m_vGeometryCen[0], pRoom->m_vGeometryCen[1], pRoom->m_vGeometryCen[2] }, aBounds[6];
        pRoom->GetRootPoint(vCen);
        for (int i = 0; i < 3; i++) {
            aBounds[i] = vCen[i] - pRoom->m_vGeometrySize[i];
            aBounds[i + 3] = vCen[i] + pRoom->m_vGeometrySize[i];
        }
        visit(pRoom->m_pBaseGeom && pRoom->m_pBaseGeom->m_Name ? pRoom->m_pBaseGeom->m_Name : "", aBounds);
    });
}

bool Inside(const float *vPos, const float *pBounds)
{
    return BoxDistance(vPos, pBounds) <= 0.0f;
}

void DrawRooms(const float *vEye)
{
    EachRoom([&](const char *, const float *pBounds) {
        if (BoxDistance(vEye, pBounds) > s_View.fRange)
            return;
        const bool bCurrent = Inside(vEye, pBounds);
        float aCorners[8][3];
        for (int i = 0; i < 8; i++)
            for (int k = 0; k < 3; k++)
                aCorners[i][k] = (i >> k) & 1 ? pBounds[k + 3] - VIEW_INSET : pBounds[k] + VIEW_INSET;
        for (int i = 0; i < 8; i++)
            for (int k = 0; k < 3; k++)
                if (!((i >> k) & 1))
                    Line(aCorners[i], aCorners[i | (1 << k)], bCurrent ? VIEW_ROOM_CURRENT : VIEW_ROOM);
    });
}

void DrawOpenings(const float *vEye)
{
    EachGeom([&](ZGEOM *pGeom) {
        if (!IsGeomType<ZROOM>(pGeom))
            return;
        const ZROOM *pRoom = static_cast<const ZROOM *>(pGeom);
        for (uint32 i = 0; i < pRoom->m_lNrExits; i++) {
            const ZROOM::ZExit *pExit = pRoom->GetExit(static_cast<uint16>(i));
            // Both rooms hold the opening.
            if (!pExit->m_pNeighbor || pExit->m_pNeighbor < pRoom || Distance(vEye, pExit->p1) > s_View.fRange)
                continue;
            const float *apPoints[] = { pExit->p1, pExit->p2, pExit->p3, pExit->p4 };
            const uint32 lRgb = pExit->IsGateOpen() ? VIEW_OPENING : VIEW_CLOSED;
            for (int k = 0; k < 4; k++)
                Line(apPoints[k], apPoints[(k + 1) % 4], lRgb);
            Line(apPoints[0], apPoints[2], lRgb, 0.35f);
            Line(apPoints[1], apPoints[3], lRgb, 0.35f);
        }
    });
}

// Follows shared edges and the links between the parts of the mesh. Doors that
// people cannot open count as open.
void FindReach(PF4RunTime::ZData *pData)
{
    if (s_Reach.pData == pData && DebugServerFrame() - s_Reach.lFrame < 60)
        return;
    s_Reach.pData = pData;
    s_Reach.lFrame = DebugServerFrame();
    ImVector<bool> &aCells = s_Reach.aCells;
    aCells.resize(0);
    aCells.resize(pData->m_iComponentCount, false);
    ZHitman3 *pPlayer = ModHitman();
    PF4::ZLocation At;
    V3 vPos;
    if (pPlayer)
        Place(pPlayer, vPos);
    if (!pPlayer || !pData->MapLocation(vPos, At) || At.Component() < 0) {
        for (bool &bReached : aCells)
            bReached = true;
        return;
    }
    // Chains of the cells each cell links to.
    struct SLink {
        int lTo;
        int lNext;
    };
    ImVector<SLink> aLinks;
    ImVector<int> aFirst;
    aFirst.resize(aCells.Size, -1);
    auto Chain = [&](int lFrom, int lTo) {
        aLinks.push_back({ lTo, aFirst[lFrom] });
        aFirst[lFrom] = aLinks.Size - 1;
    };
    for (int i = 0; i < pData->m_iNodeCount; i++) {
        const PF4RunTime::ZNode &Node = pData->m_pNodes[i];
        for (int k = Node.m_iFirstLink; k < Node.m_iLastLink; k++) {
            const PF4RunTime::ZLink &Link = pData->m_pLinks[k];
            const int lTo = pData->m_pNodes[pData->m_pGraphs[Link.m_Graph].m_iFirstNode + Link.m_iNode].m_iComponent;
            if (Node.m_iComponent >= 0 && lTo >= 0) {
                Chain(Node.m_iComponent, lTo);
                Chain(lTo, Node.m_iComponent);
            }
        }
    }
    ImVector<int> aQueue;
    aQueue.push_back(At.Component());
    aCells[At.Component()] = true;
    auto Visit = [&](int lCell) {
        if (lCell >= 0 && lCell < aCells.Size && !aCells[lCell]) {
            aCells[lCell] = true;
            aQueue.push_back(lCell);
        }
    };
    while (!aQueue.empty()) {
        const int lCell = aQueue.back();
        aQueue.pop_back();
        const PF4RunTime::ZComponent &Cell = pData->m_pComponents[lCell];
        for (int i = 0; i < Cell.m_Corners; i++)
            Visit(pData->m_pCorners[Cell.m_FirstCorner + i].m_iComponent);
        for (int i = aFirst[lCell]; i >= 0; i = aLinks[i].lNext)
            Visit(aLinks[i].lTo);
    }
}

void DrawNav(const float *vEye)
{
    PF4RunTime::ZData *pData = static_cast<PF4RunTime::ZData *>(g_pEngineData->m_pPathfinder4Data);
    if (!pData)
        return;
    FindReach(pData);
    // The lists of shapes are limited, so begin with what is near.
    enum { RINGS = 4 };
    ImVector<int> aRings[RINGS];
    for (int i = 0; i < pData->m_iComponentCount; i++) {
        const PF4RunTime::ZComponent &Cell = pData->m_pComponents[i];
        float fNear = s_View.fRange;
        for (int k = 0; k < Cell.m_Corners; k++) {
            const PF4RunTime::ZVertex &V = pData->m_pVertices[pData->m_pCorners[Cell.m_FirstCorner + k].m_iVertex];
            const float vPos[3] = { V.m_kPos[0], V.m_fHeight, V.m_kPos[1] };
            fNear = SDL_min(fNear, Distance(vEye, vPos));
        }
        if (fNear < s_View.fRange)
            aRings[static_cast<int>(fNear / s_View.fRange * RINGS)].push_back(i);
    }
    for (const auto &aRing : aRings)
        for (int lCell : aRing) {
            const PF4RunTime::ZComponent &Cell = pData->m_pComponents[lCell];
            const uint32 lRgb = s_Reach.aCells[lCell] ? VIEW_NAV : VIEW_ISLAND;
            float vFirst[3], vLast[3], vPos[3];
            for (int k = 0; k <= Cell.m_Corners; k++) {
                const int lCorner = Cell.m_FirstCorner + k % Cell.m_Corners;
                const PF4RunTime::ZVertex &V = pData->m_pVertices[pData->m_pCorners[lCorner].m_iVertex];
                vPos[0] = V.m_kPos[0];
                vPos[1] = V.m_fHeight + VIEW_LIFT;
                vPos[2] = V.m_kPos[1];
                if (!k)
                    SDL_memcpy(vFirst, vPos, sizeof(vPos));
                else {
                    const int lNext = pData->m_pCorners[Cell.m_FirstCorner + k - 1].m_iComponent;
                    // Bright where walking ends, faint between two cells.
                    if (lNext < 0 || lNext > lCell)
                        Line(vLast, vPos, lRgb, lNext < 0 ? 1.0f : 0.4f);
                    if (k >= 2 && k < Cell.m_Corners)
                        ModDraw3DTriangle(vFirst, vLast, vPos, lRgb, 0.18f, s_View.bXray);
                }
                SDL_memcpy(vLast, vPos, sizeof(vPos));
            }
        }
}

void DrawPeople(const float *vEye)
{
    EachGeom([&](ZGEOM *pGeom) {
        if (!IsGeomType<ZHM3Actor>(pGeom) || IsGeomType<ZHitman3>(pGeom))
            return;
        const ZHM3Actor *pActor = static_cast<const ZHM3Actor *>(pGeom);
        V3 vLast, vPos;
        Place(pActor, vLast);
        if (Distance(vEye, vLast) > s_View.fRange || pActor->m_Path.GetSize() <= 0)
            return;
        vLast[1] += 2.0f * VIEW_LIFT;
        for (int i = 0; i < pActor->m_Path.GetSize(); i++) {
            pActor->m_Path.GetPosition(i, vPos);
            vPos[1] += 2.0f * VIEW_LIFT;
            Line(vLast, vPos, VIEW_PATH);
            SDL_memcpy(vLast, vPos, sizeof(vPos));
        }
        ModDraw3DCircle(vLast[0], vLast[1], vLast[2], 20.0f, VIEW_PATH, 1.0f, s_View.bXray);
    });
}

uint32 TensionColor(float fTension)
{
    if (fTension >= 100.0f)
        return VIEW_THREATENING;
    if (fTension >= 60.0f)
        return VIEW_SUSPICIOUS;
    return fTension >= 30.0f ? VIEW_STRANGE : VIEW_SIGHT;
}

// How far someone sees in every direction before a wall is in the way. Finding
// that out takes a line test each, so a few people a frame are looked at anew.
enum { SIGHT_RAYS = 24,
    SIGHT_PEOPLE = 24,
    SIGHT_PER_FRAME = 3 };
struct SFan {
    REF rSeer;
    uint32 lFrame;
    float afReach[SIGHT_RAYS + 1];
} s_aFans[SIGHT_PEOPLE];

float SightReach(const float *vFrom, const float *vDir, float fRange)
{
    COLI Coli;
    SDL_zero(Coli);
    for (int i = 0; i < 3; i++) {
        Coli.lp[i] = vFrom[i];
        Coli.ln[i] = vDir[i] * fRange;
    }
    Coli.t = 1.0f;
    Coli.m_bBothSides = true;
    return g_pEngineData->m_pRoot->ChkLineColi(&Coli, GT_StdObjs, COLIMASK_Sight, -1, true, true) ? Coli.t * fRange : fRange;
}

// Direction number lRay of a seer's view, level with the ground.
void SightDirection(const SSight &Sight, int lRay, float *vDir)
{
    const float fHalf = SDL_acosf(SDL_clamp(Sight.fCone, -1.0f, 1.0f));
    const float fYaw = SDL_atan2f(Sight.vDir[0], Sight.vDir[2]) + fHalf * (2.0f * lRay / SIGHT_RAYS - 1.0f);
    vDir[0] = SDL_sinf(fYaw);
    vDir[1] = 0.0f;
    vDir[2] = SDL_cosf(fYaw);
}

void DrawSight(const float *vEye)
{
    struct SSeen {
        SSight Sight;
        float fDistance;
    };
    ImVector<SSeen> aSeers;
    SSight Sight;
    for (uint32 i = 0; SightOfSeer(i, Sight); i++) {
        const float fDistance = Distance(vEye, Sight.vPos);
        if (!Sight.bBlind && !IsGeomType<ZHitman3>(Sight.pSeer) && fDistance < s_View.fRange)
            aSeers.push_back({ Sight, fDistance });
    }
    SDL_qsort(aSeers.Data, aSeers.Size, sizeof(SSeen), [](const void *a, const void *b) {
        const float fA = static_cast<const SSeen *>(a)->fDistance, fB = static_cast<const SSeen *>(b)->fDistance;
        return fA < fB ? -1 : fA > fB;
    });
    ZHitman3 *pHitman = ModHitman();
    const uint32 lFrame = DebugServerFrame();
    int lFresh = 0;
    // Views that overlap must not hide the floor.
    const float fFill = SDL_clamp(0.3f / SDL_max(aSeers.Size, 1), 0.03f, 0.12f);
    for (int i = 0; i < SDL_min(aSeers.Size, static_cast<int>(SIGHT_PEOPLE)); i++) {
        const SSight &Seer = aSeers[i].Sight;
        SFan *pFan = &s_aFans[0];
        for (SFan &Fan : s_aFans) {
            if (Fan.rSeer == Seer.pSeer->GetRef()) {
                pFan = &Fan;
                break;
            }
            if (Fan.lFrame < pFan->lFrame)
                pFan = &Fan;
        }
        const bool bNew = pFan->rSeer != Seer.pSeer->GetRef();
        if (bNew || (lFrame - pFan->lFrame >= SIGHT_PEOPLE / SIGHT_PER_FRAME && lFresh++ < SIGHT_PER_FRAME)) {
            pFan->rSeer = Seer.pSeer->GetRef();
            pFan->lFrame = lFrame;
            for (int k = 0; k <= SIGHT_RAYS; k++) {
                float vDir[3];
                SightDirection(Seer, k, vDir);
                pFan->afReach[k] = SightReach(Seer.vPos, vDir, Seer.fRange);
            }
        }
        const ZHM3Actor *pActor = IsGeomType<ZHM3Actor>(Seer.pSeer) ? static_cast<const ZHM3Actor *>(Seer.pSeer) : 0;
        const uint32 lRgb = pActor ? TensionColor(pActor->m_fTension) : VIEW_CLOSED;
        // A person's view lies on the floor they stand on, a camera's at the camera.
        V3 vFrom;
        SDL_memcpy(vFrom, Seer.vPos, sizeof(float) * 3);
        if (pActor) {
            Place(pActor, vFrom);
            vFrom[1] += 2.0f * VIEW_LIFT;
        }
        float vLast[3];
        for (int k = 0; k <= SIGHT_RAYS; k++) {
            float vDir[3];
            SightDirection(Seer, k, vDir);
            const float vAt[3] = { vFrom[0] + vDir[0] * pFan->afReach[k], vFrom[1], vFrom[2] + vDir[2] * pFan->afReach[k] };
            if (k) {
                ModDraw3DTriangle(vFrom, vLast, vAt, lRgb, fFill, s_View.bXray);
                Line(vLast, vAt, lRgb, 0.7f);
            }
            if (!k || k == SIGHT_RAYS)
                Line(vFrom, vAt, lRgb, 0.7f);
            SDL_memcpy(vLast, vAt, sizeof(vAt));
        }
        if (pHitman && Seer.bSees47) {
            V3 vHim;
            Place(pHitman, vHim);
            vHim[1] += 120.0f;
            Line(Seer.vPos, vHim, lRgb);
        }
    }
}

// What about 47 can make people react now, as ZHitman3 tells them.
void PlayerSigns(ZHitman3 *pHitman, char *pszOut, size_t lSize)
{
    static const struct {
        uint32 lFlag;
        const char *pszText;
    } s_aSigns[] = { { VISIBLE_Attacking, "attacking" }, { VISIBLE_WeaponsNotAllowed, "armed" },
        { VISIBLE_InUnallowedZone, "trespassing" }, { VISIBLE_DraggingBody, "dragging a body" },
        { VISIBLE_HumanShield, "human shield" }, { VISIBLE_Lockpicking, "picking a lock" },
        { VISIBLE_Climbing, "climbing" }, { VISIBLE_ChangingClothes, "changing clothes" },
        { VISIBLE_KeyholeCamera, "at a keyhole" }, { VISIBLE_InCloset, "hiding" }, { VISIBLE_Sneaking, "sneaking" },
        { VISIBLE_Running, "running" } };
    pszOut[0] = 0;
    for (const auto &Sign : s_aSigns)
        if (pHitman->GetObjectVisibleFlags() & Sign.lFlag) {
            if (pszOut[0])
                SDL_strlcat(pszOut, ", ", lSize);
            SDL_strlcat(pszOut, Sign.pszText, lSize);
        }
}

// lRow puts it above other labels at the same place.
void Label(ImDrawList *pList, const SHudPicture &Picture, const float *vPos, uint32 lRgb, const char *pszText, int lRow = 0)
{
    float fU, fV, fDepth;
    if (!HighlightProject(vPos, &fU, &fV, &fDepth) || fU < 0.0f || fU > 1.0f || fV < 0.0f || fV > 1.0f)
        return;
    const float fSize = Picture.fHeight * 0.02f;
    const ImVec2 Size = HudTextSize(HudBody(), fSize, pszText);
    const ImVec2 At(Picture.fX + Picture.ProjectX(fU) - Size.x * 0.5f, Picture.fY + Picture.ProjectY(fV) - (Size.y + 3.0f) * lRow - Size.y);
    pList->AddRectFilled(ImVec2(At.x - 4.0f, At.y - 1.0f), ImVec2(At.x + Size.x + 4.0f, At.y + Size.y + 1.0f),
        HudColor(0x000000, 0.6f), 3.0f);
    HudText(pList, HudBody(), fSize, At, HudColor(lRgb, 1.0f), pszText);
}

// Over their heads, what people last noticed and how serious they took it.
void DrawNotices(ImDrawList *pList, const SHudPicture &Picture, const float *vEye, float fRange)
{
    char szText[160];
    if (ZHitman3 *pHitman = ModHitman()) {
        V3 vPos;
        Place(pHitman, vPos);
        vPos[1] += 195.0f;
        PlayerSigns(pHitman, szText, sizeof(szText));
        if (szText[0])
            Label(pList, Picture, vPos, VIEW_SUSPICIOUS, szText);
    }
    EachGeom([&](ZGEOM *pGeom) {
        if (!IsGeomType<ZHM3Actor>(pGeom) || IsGeomType<ZHitman3>(pGeom))
            return;
        V3 vPos;
        Place(pGeom, vPos);
        if (Distance(vEye, vPos) > fRange)
            return;
        const ZHM3Actor *pActor = static_cast<const ZHM3Actor *>(pGeom);
        const SModNotice *pNotice = ModNoticeOf(pActor->GetRef());
        if (!pNotice || (ModNoticeAge(*pNotice) > NOTICE_SECONDS && pActor->m_fTension < 30.0f))
            return;
        vPos[1] += 195.0f;
        SDL_snprintf(szText, sizeof(szText), "%s: %s  %.0f s ago", ModNoticeLevel(*pNotice), ModNoticeReason(*pNotice),
            ModNoticeAge(*pNotice));
        for (char *p = szText; *p; p++)
            if (*p == '_')
                *p = ' ';
        Label(pList, Picture, vPos, TensionColor(SDL_max(pActor->m_fTension, NOTICE_TENSION[SDL_clamp(pNotice->lLevel, 0, 5)])), szText, s_View.bPeople ? 1 : 0);
    });
}

int LuaDevView(lua_State *L)
{
    if (lua_isboolean(L, 1)) {
        const bool bOn = lua_toboolean(L, 1) != 0;
        s_View = { bOn, bOn, bOn, bOn, bOn, false, VIEW_RANGE };
    } else if (!lua_isnoneornil(L, 1)) {
        luaL_checktype(L, 1, LUA_TTABLE);
        SView View = { false, false, false, false, false, false, VIEW_RANGE };
        for (const SField &Field : s_aFields) {
            lua_getfield(L, 1, Field.pszName);
            View.*Field.pValue = lua_toboolean(L, -1) != 0;
            lua_pop(L, 1);
        }
        ModReadFloatField(L, 1, "range", &View.fRange);
        luaL_argcheck(L, View.fRange > 0.0f, 1, "range must be positive");
        s_View = View;
    }
    lua_createtable(L, 0, 7);
    for (const SField &Field : s_aFields)
        SetBoolField(L, Field.pszName, s_View.*Field.pValue);
    SetNumberField(L, "range", s_View.fRange);
    return 1;
}

const luaL_Reg s_aViewFunctions[] = OBM_REG_s_aViewFunctions;
} // namespace

void ModLuaRegisterView(lua_State *L)
{
    ModLuaAddNamespace(L, "dev", s_aViewFunctions);
}

bool ModLuaViewShown()
{
    return s_View.Any() && g_ModLua.bHasCamPose;
}

void ModLuaViewFrame()
{
    if (!ModLuaViewShown() || !g_pEngineData)
        return;
    const float *vEye = g_ModLua.vCamPos;
    if (s_View.bNav)
        DrawNav(vEye);
    if (s_View.bRooms)
        DrawRooms(vEye);
    if (s_View.bOpenings)
        DrawOpenings(vEye);
    if (s_View.bPeople)
        DrawPeople(vEye);
    if (s_View.bSight)
        DrawSight(vEye);
}

void ModLuaViewLabels(ImDrawList *pList, const SHudPicture &Picture)
{
    if (!ModLuaViewShown())
        return;
    const float *vEye = g_ModLua.vCamPos;
    const float fRange = SDL_min(s_View.fRange, VIEW_LABEL_RANGE);
    if (s_View.bRooms)
        EachRoom([&](const char *pszName, const float *pBounds) {
            // Names of the rooms next to this one, or the picture is full of them.
            if (BoxDistance(vEye, pBounds) > (s_View.bXray ? fRange : VIEW_ROOM_LABEL_RANGE))
                return;
            const float vPos[3] = { (pBounds[0] + pBounds[3]) * 0.5f, pBounds[1] + 20.0f, (pBounds[2] + pBounds[5]) * 0.5f };
            Label(pList, Picture, vPos, Inside(vEye, pBounds) ? VIEW_ROOM_CURRENT : VIEW_ROOM, pszName);
        });
    if (s_View.bPeople)
        EachGeom([&](ZGEOM *pGeom) {
            if (!IsGeomType<ZHM3Actor>(pGeom) || IsGeomType<ZHitman3>(pGeom))
                return;
            ZHM3Actor *pActor = static_cast<ZHM3Actor *>(pGeom);
            V3 vPos;
            Place(pActor, vPos);
            if (Distance(vEye, vPos) > fRange)
                return;
            vPos[1] += 195.0f;
            // Campaign names begin with the groups the person is in.
            const char *pszName = ActorDisplayName(pActor);
            const char *pszLast = SDL_strrchr(pszName, '!');
            char szText[160];
            SDL_snprintf(szText, sizeof(szText), "%s  %s  %.0f", pszLast ? pszLast + 1 : pszName, ModActorBehaviour(pActor), pActor->m_fTension);
            Label(pList, Picture, vPos, pActor->m_fTension >= 30.0f ? VIEW_OPENING : 0xffffff, szText);
        });
    if (s_View.bSight)
        DrawNotices(pList, Picture, vEye, fRange);
}
