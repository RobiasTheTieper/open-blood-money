#ifndef OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_REPRISALOPTIONSSDL_H
#define OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_REPRISALOPTIONSSDL_H

// The options of Hitman: Blood Money — Reprisal that the game code reads, from
// the built-in mods openblood.reprisal_weapons and openblood.reprisal_graphics
// (port/builtin_mods; docs/modding/builtin.md).

#include "openblood/engine_types.h"

class ZHitman3;

// A setting of openblood.reprisal_graphics. Each one is on by default, which is
// the game as it is, and reads as on when the built-in mods are missing.
bool ReprisalGraphicsOption(const char *pszKey);

// How many head shots during the last stand revive 47: fGameKills (the game's
// m_fDeathSequenceNrKillsAbortSequence, 3), or with SCALED LAST STAND, as in
// Reprisal, one on Rookie and Normal, two on Expert and three on Professional.
// With it the last stand also lasts 1.5 times as long on Rookie, and 47 is
// unhurt for 5 s after the revival rather than the game's 2.
float ReprisalLastStandKills(float fGameKills);
float ReprisalLastStandTimeToDie(float fGameTime);
float ReprisalLastStandGrace(float fGameGrace);

// REPRISAL HANDLING: what Reprisal changes for good. 47 walks forward 1.5 times
// as fast crouched or sneaking (CrouchSpeedPercent 150), picks up loose items from
// 140 away (PickupRadiusNormal; the game's 80, IsItemActionInRange), and finds
// the person he can push, knock out or take as a human shield in a wider box
// (ZPlayer::GetNearestEnemy, reprisalhandlingsdl.cpp).
bool ReprisalHandling();
class ZPlayer;
// The game's own front enemy for 47, which the fibre wire takes without
// SIMPLIFIED STRANGLE whatever REPRISAL HANDLING widens.
REF PortNearestFrontEnemyGameBox(ZPlayer *pPlayer);

// The options that live in the game's own flags, set again every frame
// (ZHitman3::UpdateDeathSequence, reprisaloverridesdl.cpp), so that a loaded
// game, the menus or the command line do not undo them:
// - SIMPLIFIED STRANGLE sets 47's auto crouch with the fibre wire
//   (m_bAutoCrouchWhenTighteningFiberWire, saved with the game);
// - REPRISAL HANDLING sets his forward crouch and sneak speeds;
// - SHOW BLOOD off keeps g_pSysInterface->m_bWantBlood off and, turned on
//   again, gives back what the Graphics menu's Show Blood or the NoBlood
//   option chose.
void ReprisalApplyFrameOptions(ZHitman3 *pHitman);

#endif
