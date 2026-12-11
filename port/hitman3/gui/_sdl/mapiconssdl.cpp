#include "engine/mods/_sdl/modhooks.h"
#include "hitman3/gui/_sdl/mapiconssdl.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/gui/ingamemap.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/geomsextend/zitem.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/system/_sdl/portoverride.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/locale.h"
#include <SDL3/SDL.h>

// The kind of a navigation symbol, false for other icons.
static bool ClassifyNavigation(uint32 lIcon, int32 *plKind)
{
    switch (lIcon) {
    case CMapObject::Stairs:
        *plKind = MAP_ICON_STAIRS;
        return true;
    case CMapObject::StairsUp:
        *plKind = MAP_ICON_STAIRS_UP;
        return true;
    case CMapObject::StairsDown:
        *plKind = MAP_ICON_STAIRS_DOWN;
        return true;
    case CMapObject::Ladder:
        *plKind = MAP_ICON_LADDER;
        return true;
    case CMapObject::Elevator:
        *plKind = MAP_ICON_ELEVATOR;
        return true;
    case CMapObject::SewerHole:
        *plKind = MAP_ICON_SEWER;
        return true;
    case CMapObject::PowerSwitch:
        *plKind = MAP_ICON_POWER_SWITCH;
        return true;
    case CMapObject::Vehicle:
        *plKind = MAP_ICON_VEHICLE;
        return true;
    case CMapObject::Helicopter:
        *plKind = MAP_ICON_HELICOPTER;
        return true;
    case CMapObject::Pickup:
        *plKind = MAP_ICON_PICKUP;
        return true;
    case CMapObject::Guardquarters:
        *plKind = MAP_ICON_GUARD_QUARTERS;
        return true;
    case CMapObject::ICA:
        *plKind = MAP_ICON_ICA;
        return true;
    default:
        return false;
    }
}

// The kind and role of a map icon, false for icons the list leaves out.
static bool ClassifyIcon(uint32 lIcon, int32 *plKind, int32 *plRole)
{
    *plRole = MAP_ROLE_NONE;
    switch (lIcon) {
    case CMapObject::Enemy:
        *plKind = MAP_ICON_PERSON;
        *plRole = MAP_ROLE_GUARD;
        return true;
    case CMapObject::Police:
        *plKind = MAP_ICON_PERSON;
        *plRole = MAP_ROLE_POLICE;
        return true;
    case CMapObject::Neutral:
        *plKind = MAP_ICON_PERSON;
        *plRole = MAP_ROLE_CIVILIAN;
        return true;
    case CMapObject::VIP:
        *plKind = MAP_ICON_PERSON;
        *plRole = MAP_ROLE_VIP;
        return true;
    case CMapObject::Target:
        *plKind = MAP_ICON_TARGET;
        *plRole = MAP_ROLE_TARGET;
        return true;
    case CMapObject::OptionalTarget:
        *plKind = MAP_ICON_TARGET;
        *plRole = MAP_ROLE_OPTIONAL_TARGET;
        return true;
    case CMapObject::EnemyDead:
        *plKind = MAP_ICON_DEAD;
        *plRole = MAP_ROLE_GUARD;
        return true;
    case CMapObject::PoliceDead:
        *plKind = MAP_ICON_DEAD;
        *plRole = MAP_ROLE_POLICE;
        return true;
    case CMapObject::TargetDead:
        *plKind = MAP_ICON_DEAD;
        *plRole = MAP_ROLE_TARGET;
        return true;
    case CMapObject::DeadOptionalTarget:
        *plKind = MAP_ICON_DEAD;
        *plRole = MAP_ROLE_OPTIONAL_TARGET;
        return true;
    case CMapObject::NeutralDead:
        *plKind = MAP_ICON_DEAD;
        *plRole = MAP_ROLE_CIVILIAN;
        return true;
    case CMapObject::VIPDead:
        *plKind = MAP_ICON_DEAD;
        *plRole = MAP_ROLE_VIP;
        return true;
    case CMapObject::InterestPoint:
        *plKind = MAP_ICON_POINT_OF_INTEREST;
        return true;
    case CMapObject::ExitPoint:
        *plKind = MAP_ICON_EXIT;
        return true;
    default:
        return false;
    }
}

// The map's live icons (SIconInstance entries, the difficulty's choice already
// applied) and the legend's map group.
OBM_PRIVATE_MEMBER(IngameMapIcons, CIngameMap, REFTAB, m_rtIcons);
OBM_PRIVATE_MEMBER(IngameMapLegendGroup, CIngameMap, SMapGroup *, m_pLegendGroup);
OBM_PRIVATE_MEMBER(IngameMapTexts, CIngameMap, REFTAB, m_rtTexts);
typedef SMapGroup *IngameMapFindGroupFn(ZGEOM *);
OBM_PRIVATE_MEMBER(IngameMapFindGroup, CIngameMap, IngameMapFindGroupFn, FindMapGroup);

// The legend's icon sets (Icons_Diff1 to Icons_Diff4, one per difficulty):
// sample icons laid out in the level for the map's legend. The map keeps the
// set of the current difficulty; their parent holds them all.
static const ZGEOM *MapLegendRoot(const CIngameMap *pMap)
{
    const SMapGroup *pGroup = pMap->*OBM_PRIVATE(IngameMapLegendGroup);
    const ZGEOM *pSet = pGroup ? ZGEOM::RefToPtr(pGroup->rMapGroup) : 0;
    if (!pSet)
        return 0;
    const char *pszName = BaseGeomName(pSet->m_pBaseGeom);
    if (pszName && SDL_strncmp(pszName, "Icons_Diff", 10) == 0 && pSet->Parent())
        return pSet->Parent();
    return pSet;
}

// Whether a geom is in the map legend's icon sets, which are not people or
// places.
static bool InMapLegend(const ZGEOM *pLegend, const ZGEOM *pGeom)
{
    for (const ZGEOM *p = pGeom; p && pLegend; p = p->Parent()) {
        if (p == pLegend)
            return true;
    }
    return false;
}

// The icon's geom, or the owner of an item someone carries, as the map does;
// none for the legend's sample icons.
static ZGEOM *IconGeom(const ZGEOM *pLegend, const SIconInstance *pIcon)
{
    ZGEOM *pGeom = ZGEOM::RefToPtr(pIcon->rGeomObj);
    if (InMapLegend(pLegend, pGeom))
        return 0;
    if (pGeom && (IsGeomType<ZItem>(pGeom) || IsGeomType<ZItemWeapon>(pGeom))) {
        ZGEOM *pOwner = static_cast<ZItem *>(pGeom)->GetItemOwner();
        pGeom = pOwner ? pOwner : pGeom;
    }
    return pGeom && pGeom->Active() && pIcon->bVisible ? pGeom : 0;
}

OBM_PRIVATE_MEMBER(IngameMapGroups, CIngameMap, REFTAB, m_rtGroups);

// The map 47 is on, as Reprisal's minimap follows him from floor to floor:
// the map group that holds him, else the one he was last in, else the first,
// as the pause map opens.
static REF CurrentMapGroup(CIngameMap *pMap, ZHitman3 *pHitman)
{
    static const CIngameMap *s_pMap = 0;
    static REF s_rGroup = 0;
    if (s_pMap != pMap) {
        s_pMap = pMap;
        s_rGroup = 0;
    }
    const SMapGroup *pGroup = pHitman ? (pMap->*OBM_PRIVATE(IngameMapFindGroup))(pHitman) : 0;
    if (pGroup)
        s_rGroup = pGroup->rMapGroup;
    if (!s_rGroup) {
        pGroup = reinterpret_cast<const SMapGroup *>((pMap->*OBM_PRIVATE(IngameMapGroups)).GetRefPtrNr(0));
        if (pGroup)
            s_rGroup = pGroup->rMapGroup;
    }
    return s_rGroup;
}

// Whether a geom is on the given map (CIngameMap::IsIconVisible).
static bool OnMapGroup(CIngameMap *pMap, ZGEOM *pGeom, REF rGroup)
{
    const SMapGroup *pGroup = (pMap->*OBM_PRIVATE(IngameMapFindGroup))(pGeom);
    return pGroup && rGroup && pGroup->rMapGroup == rGroup;
}

int32 MapIconsGather(SMapIconSDL *pIcons, int32 lMax, bool bNavigation)
{
    if (!g_pGameData || lMax <= 0)
        return 0;
    CIngameMap *pMap = GetHM3GameData()->GetIngameMap();
    if (!pMap)
        return 0;
    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    const REF rCurrent = CurrentMapGroup(pMap, pHitman);
    const ZGEOM *pLegend = MapLegendRoot(pMap);
    int32 lCount = 0;
    REFTAB &Icons = pMap->*OBM_PRIVATE(IngameMapIcons);
    RefRun Run;
    Icons.RunInitNxtRef(&Run);
    for (REF *pRef = Icons.RunNxtRefPtr(&Run); pRef && lCount != lMax; pRef = Icons.RunNxtRefPtr(&Run)) {
        const SIconInstance *pIcon = reinterpret_cast<const SIconInstance *>(pRef);
        int32 lKind;
        int32 lRole;
        if (!ClassifyIcon(PortModMapIcon(pIcon->rGeomObj, pIcon->iIconIndex), &lKind, &lRole)) {
            if (!bNavigation || !ClassifyNavigation(pIcon->iIconIndex, &lKind))
                continue;
        }
        ZGEOM *pGeom = IconGeom(pLegend, pIcon);
        if (!pGeom || pGeom == pHitman)
            continue;
        SMapIconSDL &Out = pIcons[lCount++];
        Out.lKind = lKind;
        Out.lRole = lRole;
        Out.pGeom = pGeom;
        Out.vPosition[0] = 0.0f;
        Out.vPosition[1] = 0.0f;
        Out.vPosition[2] = 0.0f;
        pGeom->GetRootPoint(Out.vPosition);
        Out.bCurrent = OnMapGroup(pMap, pGeom, rCurrent);
    }
    return lCount;
}

int32 MapLabelsGather(SMapLabelSDL *pLabels, int32 lMax)
{
    if (!g_pGameData || lMax <= 0)
        return 0;
    CIngameMap *pMap = GetHM3GameData()->GetIngameMap();
    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    if (!pMap || !pHitman)
        return 0;
    const REF rCurrent = CurrentMapGroup(pMap, pHitman);
    const ZGEOM *pLegend = MapLegendRoot(pMap);
    int32 lCount = 0;
    REFTAB &Texts = pMap->*OBM_PRIVATE(IngameMapTexts);
    RefRun Run;
    Texts.RunInitNxtRef(&Run);
    for (REF *pRef = Texts.RunNxtRefPtr(&Run); pRef && lCount != lMax; pRef = Texts.RunNxtRefPtr(&Run)) {
        const SMapText *pText = reinterpret_cast<const SMapText *>(pRef);
        ZGEOM *pGeom = ZGEOM::RefToPtr(pText->rGeomObj);
        if (!pGeom || !pText->bVisible || !pText->szText[0] || InMapLegend(pLegend, pGeom))
            continue;
        // A leading % marks literal text; anything else names a string, as
        // CMapIconDraw::AddText resolves it.
        const char *pszText = pText->szText[0] == '%' ? pText->szText + 1 : g_pEngineData->m_pLocaleResources->GetResourceText("", pText->szText);
        if (!pszText || !pszText[0])
            continue;
        SMapLabelSDL &Out = pLabels[lCount++];
        SDL_strlcpy(Out.szText, pszText, sizeof(Out.szText));
        Out.vPosition[0] = 0.0f;
        Out.vPosition[1] = 0.0f;
        Out.vPosition[2] = 0.0f;
        pGeom->GetRootPoint(Out.vPosition);
        Out.bCurrent = OnMapGroup(pMap, pGeom, rCurrent);
    }
    return lCount;
}

const char *MapIconKindName(int32 lKind)
{
    switch (lKind) {
    case MAP_ICON_PERSON:
        return "person";
    case MAP_ICON_DEAD:
        return "dead";
    case MAP_ICON_TARGET:
        return "target";
    case MAP_ICON_POINT_OF_INTEREST:
        return "point_of_interest";
    case MAP_ICON_EXIT:
        return "exit";
    case MAP_ICON_STAIRS:
        return "stairs";
    case MAP_ICON_STAIRS_UP:
        return "stairs_up";
    case MAP_ICON_STAIRS_DOWN:
        return "stairs_down";
    case MAP_ICON_LADDER:
        return "ladder";
    case MAP_ICON_ELEVATOR:
        return "elevator";
    case MAP_ICON_SEWER:
        return "sewer";
    case MAP_ICON_POWER_SWITCH:
        return "power_switch";
    case MAP_ICON_VEHICLE:
        return "vehicle";
    case MAP_ICON_HELICOPTER:
        return "helicopter";
    case MAP_ICON_PICKUP:
        return "pickup";
    case MAP_ICON_GUARD_QUARTERS:
        return "guard_quarters";
    case MAP_ICON_ICA:
        return "ica";
    default:
        return "other";
    }
}

const char *MapIconRoleName(int32 lRole)
{
    switch (lRole) {
    case MAP_ROLE_GUARD:
        return "guard";
    case MAP_ROLE_POLICE:
        return "police";
    case MAP_ROLE_CIVILIAN:
        return "civilian";
    case MAP_ROLE_VIP:
        return "vip";
    case MAP_ROLE_TARGET:
        return "target";
    case MAP_ROLE_OPTIONAL_TARGET:
        return "optional_target";
    default:
        return "";
    }
}
