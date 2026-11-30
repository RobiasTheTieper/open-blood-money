#ifndef OPENBLOOD_PORT_HITMAN3_GUI__SDL_MAPICONSSDL_H
#define OPENBLOOD_PORT_HITMAN3_GUI__SDL_MAPICONSSDL_H

#include "openblood/engine_types.h"

class ZGEOM;

// The pause map's live icons (CIngameMap) as the port's HUD additions use
// them: Instinct mode's markers (reprisalsdl.cpp) and Lua's
// obm.world.map_icons. The difficulty's choice of icons is already applied,
// so the list holds what the pause map would show.

enum EMapIconKindSDL {
    MAP_ICON_PERSON = 0,
    MAP_ICON_DEAD,
    MAP_ICON_TARGET,
    MAP_ICON_POINT_OF_INTEREST,
    MAP_ICON_EXIT
};

// Who a person or body icon stands for.
enum EMapIconRoleSDL {
    MAP_ROLE_NONE = 0,
    MAP_ROLE_GUARD,
    MAP_ROLE_POLICE,
    MAP_ROLE_CIVILIAN,
    MAP_ROLE_VIP,
    MAP_ROLE_TARGET,
    MAP_ROLE_OPTIONAL_TARGET
};

struct SMapIconSDL {
    int32 lKind;
    int32 lRole;
    // The icon's object: the person, the place, or the owner of a carried
    // item, as the map shows it.
    ZGEOM *pGeom;
    float vPosition[3];
};

// Fills pIcons with up to lMax icons and returns how many. Leaves out 47, the
// map legend's sample icons, hidden or inactive icons and the kinds the list
// has no use for.
int32 MapIconsGather(SMapIconSDL *pIcons, int32 lMax);
const char *MapIconKindName(int32 lKind);
const char *MapIconRoleName(int32 lRole);

#endif
