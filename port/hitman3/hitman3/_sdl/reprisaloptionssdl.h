#ifndef OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_REPRISALOPTIONSSDL_H
#define OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_REPRISALOPTIONSSDL_H

// The options of Hitman: Blood Money — Reprisal that the game code reads, from
// the built-in mods openblood.reprisal_weapons and openblood.reprisal_graphics
// (port/builtin_mods; docs/modding/builtin.md).

class ZHitman3;

// A setting of openblood.reprisal_graphics. Each one is on by default, which is
// the game as it is, and reads as on when the built-in mods are missing.
bool ReprisalGraphicsOption(const char *pszKey);

// How many head shots during the last stand revive 47: fGameKills (the game's
// m_fDeathSequenceNrKillsAbortSequence, 3), or with SCALED LAST STAND one on
// Rookie, two on Normal and three on Expert and Professional.
float ReprisalLastStandKills(float fGameKills);

// The options that live in the game's own flags, set again every frame
// (ZHitman3::UpdateDeathSequence, reprisaloverridesdl.cpp), so that a loaded
// game, the menus or the command line do not undo them:
// - SIMPLIFIED STRANGLE sets 47's auto crouch with the fibre wire
//   (m_bAutoCrouchWhenTighteningFiberWire, saved with the game);
// - SHOW BLOOD off keeps g_pSysInterface->m_bWantBlood off and, turned on
//   again, gives back what the Graphics menu's Show Blood or the NoBlood
//   option chose.
void ReprisalApplyFrameOptions(ZHitman3 *pHitman);

#endif
