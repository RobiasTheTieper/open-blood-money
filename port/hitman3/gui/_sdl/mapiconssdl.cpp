#include "hitman3/gui/_sdl/mapiconssdl.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/gui/ingamemap.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/geomsextend/zitem.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/system/_sdl/portoverride.h"
#include <SDL3/SDL.h>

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
static bool InMapLegend(const CIngameMap *pMap, const ZGEOM *pGeom)
{
    const ZGEOM *pLegend = MapLegendRoot(pMap);
    for (const ZGEOM *p = pGeom; p && pLegend; p = p->Parent()) {
        if (p == pLegend)
            return true;
    }
    return false;
}

// The icon's geom, or the owner of an item someone carries, as the map does;
// none for the legend's sample icons.
static ZGEOM *IconGeom(const CIngameMap *pMap, const SIconInstance *pIcon)
{
    ZGEOM *pGeom = ZGEOM::RefToPtr(pIcon->rGeomObj);
    if (InMapLegend(pMap, pGeom))
        return 0;
    if (pGeom && (IsGeomType<ZItem>(pGeom) || IsGeomType<ZItemWeapon>(pGeom))) {
        ZGEOM *pOwner = static_cast<ZItem *>(pGeom)->GetItemOwner();
        pGeom = pOwner ? pOwner : pGeom;
    }
    return pGeom && pGeom->Active() && pIcon->bVisible ? pGeom : 0;
}

int32 MapIconsGather(SMapIconSDL *pIcons, int32 lMax)
{
    if (!g_pGameData || lMax <= 0)
        return 0;
    CIngameMap *pMap = GetHM3GameData()->GetIngameMap();
    if (!pMap)
        return 0;
    const ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    int32 lCount = 0;
    REFTAB &Icons = pMap->*OBM_PRIVATE(IngameMapIcons);
    RefRun Run;
    Icons.RunInitNxtRef(&Run);
    for (REF *pRef = Icons.RunNxtRefPtr(&Run); pRef && lCount != lMax; pRef = Icons.RunNxtRefPtr(&Run)) {
        const SIconInstance *pIcon = reinterpret_cast<const SIconInstance *>(pRef);
        int32 lKind;
        int32 lRole;
        if (!ClassifyIcon(pIcon->iIconIndex, &lKind, &lRole))
            continue;
        ZGEOM *pGeom = IconGeom(pMap, pIcon);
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
