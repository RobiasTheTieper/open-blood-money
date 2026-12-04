#ifndef OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_REPRISALOPTIONSSDL_H
#define OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_REPRISALOPTIONSSDL_H

// The options of Hitman: Blood Money — Reprisal that the game code reads, from
// the built-in mods openblood.reprisal_weapons and openblood.reprisal_graphics
// (port/builtin_mods; docs/modding/builtin.md). The rules are Reprisal's
// (docs/development/reprisal-differences/gameplay-rules.md).

#include "openblood/engine_types.h"

class ZHitman3;

// A setting of openblood.reprisal_graphics. Each one is on by default, which is
// the game as it is, and reads as on when the built-in mods are missing.
bool ReprisalGraphicsOption(const char *pszKey);

// SIMPLIFY STRANGLE: Reprisal's AutoCrouchWhenTighteningFiberWire, 0 Disabled,
// 1 Classic or 2 Enhanced, or -1 with the option Off (the game's fibre wire).
int32 ReprisalStrangleMode();

// SCALED LAST STAND, as in Reprisal: how many head shots revive 47 (fGameKills,
// the game's m_fDeathSequenceNrKillsAbortSequence of 3, without it), how long
// the last stand lasts and how long he is unhurt after it.
bool ReprisalLastStand();
float ReprisalLastStandKills(float fGameKills);
float ReprisalLastStandTimeToDie(float fGameTime);
float ReprisalLastStandGrace(float fGameGrace);
// Follows 47's last stand each frame and after it ends: the objective line, the
// HUD's draining health and the tutorial popup (ZHitman3::UpdateDeathSequence,
// reprisaloverridesdl.cpp).
void ReprisalLastStandTrack(ZHitman3 *pHitman);
// The skip input (Start, or Esc on the keyboard; ZGui::ClassFrameUpdate) during
// the last stand, and whether it was given since the last call.
void ReprisalLastStandRequestSkip();
bool ReprisalLastStandTakeSkip();
// The last stand for the Lua HUD (obm.player.last_stand): false outside it.
// fElapsed and fDuration are in seconds of game time; bSkipShown is true once
// the skip prompt shows (716 ms after the start, ZFeralSkipLastStandUIGamepad).
bool ReprisalLastStandState(float *pfElapsed, float *pfDuration, int32 *plNeeded, int32 *plKills, bool *pbSkipShown);

// The first-time popups that Reprisal shows once per profile: 1 the last
// stand's (LastStandTutorialPopup), 2 the hot-swap's (OutOfAmmoHotSwapPopup).
// The Lua HUD keeps whether each was seen and draws them; without it both read
// as seen, so none is asked for.
static const int32 REPRISAL_POPUP_NONE = 0;
static const int32 REPRISAL_POPUP_LAST_STAND = 1;
static const int32 REPRISAL_POPUP_HOT_SWAP = 2;
void ReprisalSetPopupsSeen(bool bLastStand, bool bHotSwap);
bool ReprisalPopupSeen(int32 lPopup);
void ReprisalRequestPopup(int32 lPopup);
// The popup the game asks to show now, once, with its number (the head shots
// for the last stand's), or REPRISAL_POPUP_NONE. A popup taken counts as open
// until ReprisalClosePopup: like Reprisal's popup menus, it keeps the game's
// own controls (the pause menu, the last stand's skip) from reading the press.
int32 ReprisalTakePopup(int32 *plNumber);
void ReprisalClosePopup();
bool ReprisalPopupOpen();

// Whether 47 is too busy for the hot-swap's inventory, as Reprisal's 0x1698ab0
// tests: climbing, on a ladder or drainpipe, dead, lining up a kill or jumping
// to a balcony, or in a link action other than a throw.
bool ReprisalHitmanBusy(ZHitman3 *pHitman);

// Reprisal's ammunition warning for the HUD (ShowAmmoWarnings): "RELOADING",
// "RELOAD", "NO AMMO", "LOW AMMO" or 0, and whether it pulses.
const char *ReprisalAmmoWarning(ZHitman3 *pHitman, bool *pbPulsing);

// REPRISAL HANDLING: what Reprisal changes for good. 47 walks forward 1.5 times
// as fast crouched or sneaking (CrouchSpeedPercent 150), picks up loose items from
// 140 away (PickupRadiusNormal; the game's 80, IsItemActionInRange), and finds
// the person he can push, knock out or take as a human shield in a wider box
// (ZPlayer::GetNearestEnemy, reprisalhandlingsdl.cpp).
bool ReprisalHandling();
// Reprisal's PickupRadiusNormal (registered default) for loose items, where the
// game has 80. Its PickupRadiusAmmo (60) and PickupRadiusFromActor (140) are
// the game's own values.
static const float REPRISAL_PICKUP_RADIUS_NORMAL = 140.0f;
class ZPlayer;
// The game's own front enemy for 47, which the fibre wire takes in SIMPLIFY
// STRANGLE's Disabled and Classic, whatever REPRISAL HANDLING widens.
REF PortNearestFrontEnemyGameBox(ZPlayer *pPlayer);

// The options that live in the game's own flags, set again every frame
// (ZHitman3::UpdateDeathSequence, reprisaloverridesdl.cpp), so that a loaded
// game, the menus or the command line do not undo them:
// - SIMPLIFY STRANGLE sets 47's auto crouch with the fibre wire
//   (m_bAutoCrouchWhenTighteningFiberWire, saved with the game): off in
//   Disabled, on in Classic and Enhanced;
// - REPRISAL HANDLING sets his forward crouch and sneak speeds;
// - SHOW BLOOD off keeps g_pSysInterface->m_bWantBlood off and, turned on
//   again, gives back what the Graphics menu's Show Blood or the NoBlood
//   option chose.
void ReprisalApplyFrameOptions(ZHitman3 *pHitman);

#endif
