#ifndef OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_LAUNCHERSDL_H
#define OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_LAUNCHERSDL_H

// The window shown when the game starts without a game path on the command line:
// Play, Quick Play, Contracts, Mods and Settings. Returns true to play
// LauncherGameSource(); the game then keeps the launcher's window.
bool LauncherRun();
void LauncherRequestReturn();

class ZLevelLinking;
void ApplyLauncherLoadout(ZLevelLinking *level);

// The mission page's loadout (launcherloadoutsdl.cpp): the Silverballer and one
// other weapon (0 for none), each weapon's upgrades, and the equipment
// upgrades. Setting an upgrade applies its prerequisites and exclusions.
int LoadoutWeaponCount();
const char *LoadoutWeaponName(int weapon);
bool *LoadoutCarrySilverballer();
int *LoadoutLongGun();
int LoadoutExtraWeaponCount();
const char *LoadoutExtraWeaponName(int weapon);
int *LoadoutExtraWeapon();
int LoadoutUpgradeCount(int weapon);
const char *LoadoutUpgradeName(int weapon, int upgrade);
bool LoadoutUpgradeOn(int weapon, int upgrade);
void LoadoutSetUpgrade(int weapon, int upgrade, bool enabled);
void LoadoutSetAllUpgrades(int weapon, bool enabled);
int LoadoutEquipmentCount();
const char *LoadoutEquipmentName(int index);
bool LoadoutEquipmentOn(int index);
void LoadoutSetEquipment(int index, bool enabled);
void LoadoutSetAllEquipment(bool enabled);
// The loadout as one line for a saved slot, and back.
void LoadoutToText(char *pszText, int lSize);
void LoadoutFromText(const char *pszText);
const char *LauncherQuickStartScene();
void LauncherApplyQuickStart(ZLevelLinking *pLevel);
// Configures quick-start directly from CLI (--mission / --difficulty / --loadout / --contract)
// without opening the launcher window.
void LauncherSetCliQuickStart(int lMission, int lDifficulty, const char *pszLoadout, const char *pszContract);

// The PC installation folder or ZIP archive the launcher plays.
const char *LauncherGameSource();

// The launcher's text font (Barlow Medium, TrueType), for the in-game HUD
// elements the port draws itself.
const unsigned char *LauncherFontData(int *plSize);
// Barlow Condensed SemiBold: the launcher's titles and the HUD's labels.
const unsigned char *LauncherCondensedFontData(int *plSize);
// Barlow Condensed Bold: the HUD's heavy lettering.
const unsigned char *LauncherHeavyFontData(int *plSize);

#endif
