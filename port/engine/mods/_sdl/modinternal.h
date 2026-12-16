#pragma once

#include "engine/mods/_sdl/modmanager.h"
#include "engine/mods/_sdl/modjson.h"

namespace ModInternal {

enum { MOD_VFS_PREFIX_CACHE = 8 };

struct SModVfsPrefix {
    char szPrefix[64];
    bool bHas;
};

// The last file ModVfsReadRange unpacked.
struct SModVfsCache {
    char szPath[USER_FILE_MAX_PATH];
    void *pData;
    size_t lSize;
};

struct SModManagerState {
    bool bInitialized;
    bool bSafeMode;
    SModInfo aMods[MOD_MAX_COUNT];
    int32 lModCount;
    // The built-in mods come first in aMods: aMods[0] to aMods[lBuiltinCount - 1].
    int32 lBuiltinCount;
    // The built-in mods folder is being scanned (TryLoadCandidate).
    bool bScanningBuiltin;
    char szBuiltinFolder[USER_FILE_MAX_PATH];
    // The bundled mods folder is being scanned: its mods are installed mods,
    // and one whose id a mod the player installed already uses is skipped.
    bool bScanningBundled;
    char szBundledFolder[USER_FILE_MAX_PATH];
    // Indices into aMods of the active mods, dependencies first.
    int32 alActiveOrder[MOD_MAX_COUNT];
    int32 lActiveOrderCount;
    char szActiveGamemode[64];
    char szStoredGamemode[64];
    // The main-menu gamemode this game runs (ModManagerSetLaunchGamemode).
    char szLaunchGamemode[64];
    char szActiveCustomLevel[64];
    char szLevelOwner[64];
    char szSaveFolder[96];
    SModVfsPrefix aPrefixes[MOD_VFS_PREFIX_CACHE];
    int32 lPrefixCount;
    SModVfsCache Cache;
    SDL_Mutex *pVfsLock;
};

extern SModManagerState s_Mods;
void DiscoverPackages(const char *overrideDir);

int32 FindModIndex(const char *pszId);

void AppendNotice(SModInfo *pMod, const char *pszFormat, const char *pszArg);
void ClearPackages();

bool IsToggle(const SModInfo &Mod, const char *pszKey);
bool BuiltinToggledOn(const SModInfo &Mod);
bool GamemodeUsable(const SModInfo &Mod);
bool GamemodeAvailable(const SModInfo &Mod);
void RecomputeActivation();
void ValidateActiveGamemode();

void ParseSetting(const SModJson *pItem, SModSettingDef &Def, const char *pszKey, SModInfo *pMod);
void ParseBindings(const SModJson *pBindings, SModInfo *pOut);
void LoadModSettings(SModInfo *pMod);
SModJson *BuildModsJson(bool bForSave);
void LoadConfig();

void InvalidateVfsCache();

} // namespace ModInternal
