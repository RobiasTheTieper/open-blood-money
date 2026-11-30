#ifndef OPENBLOOD_PORT_ENGINE_MODS__SDL_MODHOOKS_H
#define OPENBLOOD_PORT_ENGINE_MODS__SDL_MODHOOKS_H

#include "openblood/engine_types.h"

// What the port's versions of game functions tell the Lua mod runtime
// (modlua.cpp, docs/modding/README.md). The game source has no calls to them: the
// port replaces the game functions concerned (port/overrides.json,
// docs/development/port/overrides.md).

class ZScriptC;
struct _SCRIPTIMPORTS;
typedef _SCRIPTIMPORTS SCRIPTIMPORT;
struct _sDifficultySettings;

// The vanilla HUD elements a mod can hide (obm.hud.set_vanilla_visible).
enum EModHudElement {
    MOD_HUD_HEALTH = 0,
    MOD_HUD_WEAPON = 1,
    MOD_HUD_COMPASS = 2,
    MOD_HUD_CROSSHAIR = 3,
    MOD_HUD_INFO = 4,
    MOD_HUD_ACTIONS = 5,
    MOD_HUD_RATING = 6,
    MOD_HUD_COUNT = 7
};

bool PortModHudElementHidden(int32 lElement);

void PortModOnActorKilled(REF rActor);
// ZHM3LevelControl::WeaponUsed: the weapon a death is credited to.
void PortModOnWeaponUsed(REF rWeapon, REF rVictim);
void PortModOnWeaponFired(REF rWeapon);
// True when a gamemode with custom mission rules takes over the outcome.
bool PortModSuppressMissionOutcome(bool bFailed, const char *pszReason);
void PortModApplyDifficulty(_sDifficultySettings *pSettings);

// The scene scripts: a script finished loading, its scheduled update is due
// (true when a Lua replacement or a disabled script consumed it), a message
// arrived (false when Lua consumed it), and the scene's script library is about
// to be unloaded.
void PortModScriptLoaded(ZScriptC *pScript, const char *pszScriptName, const SCRIPTIMPORT *pImports, const char *pDataBlock);
bool PortModScriptUpdate(ZScriptC *pScript);
bool PortModScriptOnMessage(ZScriptC *pScript, uint16 lMsg, void *pData);
void PortModScriptsUnloaded();

#endif
