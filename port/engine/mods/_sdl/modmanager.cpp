#include "engine/mods/_sdl/modinternal.h"
#include "engine/system/_sdl/settingssdl.h"

using namespace ModInternal;

struct SModCliOverrides {
    char szModsDir[USER_FILE_MAX_PATH];
    bool bOnlyMods;
    char aszEnable[MOD_MAX_COUNT][64];
    int32 lEnableCount;
    char aszDisable[MOD_MAX_COUNT][64];
    int32 lDisableCount;
    char szGamemode[64];
};

SModManagerState ModInternal::s_Mods;
static SModCliOverrides s_ModCli;

void ModManagerClearCliOverrides()
{
    SDL_zero(s_ModCli);
}

void ModManagerSetCliModsDir(const char *pszDir)
{
    SDL_strlcpy(s_ModCli.szModsDir, pszDir ? pszDir : "", sizeof(s_ModCli.szModsDir));
}

void ModManagerSetCliOnlyMods(bool bOnly)
{
    s_ModCli.bOnlyMods = bOnly;
}

void ModManagerAddCliEnableMod(const char *pszId)
{
    if (!pszId || !pszId[0] || s_ModCli.lEnableCount >= MOD_MAX_COUNT)
        return;
    SDL_strlcpy(s_ModCli.aszEnable[s_ModCli.lEnableCount++], pszId, sizeof(s_ModCli.aszEnable[0]));
}

void ModManagerAddCliDisableMod(const char *pszId)
{
    if (!pszId || !pszId[0] || s_ModCli.lDisableCount >= MOD_MAX_COUNT)
        return;
    SDL_strlcpy(s_ModCli.aszDisable[s_ModCli.lDisableCount++], pszId, sizeof(s_ModCli.aszDisable[0]));
}

void ModManagerSetCliGamemode(const char *pszId)
{
    SDL_strlcpy(s_ModCli.szGamemode, pszId ? pszId : "", sizeof(s_ModCli.szGamemode));
}

// The usable mod with this id (error entries never match).
int32 ModInternal::FindModIndex(const char *pszId)
{
    if (!pszId || !pszId[0])
        return -1;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (!s_Mods.aMods[i].bError && SDL_strcasecmp(s_Mods.aMods[i].szId, pszId) == 0)
            return i;
    }
    return -1;
}

void ModManagerInit(bool bNoMods)
{
    if (s_Mods.bInitialized)
        return;
    SDL_zero(s_Mods);
    s_Mods.bInitialized = true;
    s_Mods.pVfsLock = SDL_CreateMutex();
    SettingsSetModsProvider(BuildModsJson);
    const char *pszNoMods = SDL_getenv("OPENBLOOD_NO_MODS");
    s_Mods.bSafeMode = bNoMods || (pszNoMods && pszNoMods[0] && SDL_strcmp(pszNoMods, "0") != 0);
    ModManagerRefresh();
}

void ModManagerRefresh()
{
    ClearPackages();
    DiscoverPackages(s_ModCli.szModsDir);
    if (s_Mods.bSafeMode) {
        RecomputeActivation();
        return;
    }

    s_Mods.szActiveGamemode[0] = 0;
    LoadConfig();
    // Keep effective values for the launcher and config dumps, but only serialize
    // stored preferences on disk. Explicit launcher edits update both.
    SDL_strlcpy(s_Mods.szStoredGamemode, s_Mods.szActiveGamemode, sizeof(s_Mods.szStoredGamemode));
    for (int32 i = 0; i < s_Mods.lModCount; i++)
        s_Mods.aMods[i].bStoredEnabled = s_Mods.aMods[i].bEnabled;
    // Env overrides (OPENBLOOD_ONLY_MODS, OPENBLOOD_ENABLE_MOD, OPENBLOOD_GAMEMODE, OPENBLOOD_CUSTOM_LEVEL).
    const char *pszOnly = SDL_getenv("OPENBLOOD_ONLY_MODS");
    if (s_ModCli.bOnlyMods || (pszOnly && pszOnly[0] && SDL_strcmp(pszOnly, "0") != 0)) {
        for (int32 i = s_Mods.lBuiltinCount; i < s_Mods.lModCount; i++)
            s_Mods.aMods[i].bEnabled = false;
    }
    const char *pszEnable = SDL_getenv("OPENBLOOD_ENABLE_MOD");
    if (pszEnable && pszEnable[0]) {
        char szList[512];
        SDL_strlcpy(szList, pszEnable, sizeof(szList));
        char *pTok = szList;
        while (pTok && *pTok) {
            char *pComma = SDL_strchr(pTok, ',');
            if (pComma)
                *pComma = 0;
            while (*pTok == ' ')
                pTok++;
            const int32 j = FindModIndex(pTok);
            if (j >= 0 && !s_Mods.aMods[j].bBuiltin)
                s_Mods.aMods[j].bEnabled = true;
            pTok = pComma ? (pComma + 1) : 0;
        }
    }
    for (int32 i = 0; i < s_ModCli.lEnableCount; i++) {
        const int32 j = FindModIndex(s_ModCli.aszEnable[i]);
        if (j >= 0 && !s_Mods.aMods[j].bBuiltin)
            s_Mods.aMods[j].bEnabled = true;
    }
    for (int32 i = 0; i < s_ModCli.lDisableCount; i++) {
        const int32 j = FindModIndex(s_ModCli.aszDisable[i]);
        if (j >= 0 && !s_Mods.aMods[j].bBuiltin)
            s_Mods.aMods[j].bEnabled = false;
    }
    const char *pszMode = s_ModCli.szGamemode[0] ? s_ModCli.szGamemode : SDL_getenv("OPENBLOOD_GAMEMODE");
    if (pszMode && pszMode[0]) {
        if (SDL_strcasecmp(pszMode, "campaign") == 0 || SDL_strcasecmp(pszMode, "none") == 0) {
            s_Mods.szActiveGamemode[0] = 0;
        } else {
            SDL_strlcpy(s_Mods.szActiveGamemode, pszMode, sizeof(s_Mods.szActiveGamemode));
            for (int32 i = 0; i < s_Mods.lModCount; i++) {
                if (s_Mods.aMods[i].bHasGamemode && SDL_strcasecmp(s_Mods.aMods[i].szGamemodeId, pszMode) == 0) {
                    // A main-menu gamemode runs as if started from its entry.
                    if (s_Mods.aMods[i].bMenuGamemode) {
                        SDL_strlcpy(s_Mods.szLaunchGamemode, pszMode, sizeof(s_Mods.szLaunchGamemode));
                        s_Mods.szActiveGamemode[0] = 0;
                    }
                    if (!s_Mods.aMods[i].bBuiltin)
                        s_Mods.aMods[i].bEnabled = true;
                }
            }
        }
    }
    const char *pszCustomLvl = SDL_getenv("OPENBLOOD_CUSTOM_LEVEL");
    if (pszCustomLvl && pszCustomLvl[0])
        SDL_strlcpy(s_Mods.szActiveCustomLevel, pszCustomLvl, sizeof(s_Mods.szActiveCustomLevel));
    ValidateActiveGamemode();
    RecomputeActivation();
    SDL_Log("mods: discovered %d mod(s), %d active, and %d built-in from %s", ModManagerUserCount(),
        ModManagerUserActiveCount(), s_Mods.lBuiltinCount, ModManagerBuiltinFolder()[0] ? ModManagerBuiltinFolder() : "nowhere");
}

void ModManagerSave()
{
    if (!s_Mods.bInitialized || s_Mods.bSafeMode)
        return;
    SettingsSave();
}

void ModManagerShutdown()
{
    if (!s_Mods.bInitialized)
        return;
    SettingsSetModsProvider(0);
    ClearPackages();
    if (s_Mods.pVfsLock)
        SDL_DestroyMutex(s_Mods.pVfsLock);
    s_Mods.pVfsLock = 0;
    s_Mods.bInitialized = false;
}

bool ModManagerSafeMode()
{
    return s_Mods.bSafeMode;
}

int32 ModManagerCount()
{
    return s_Mods.lModCount;
}

const SModInfo *ModManagerGet(int32 lIndex)
{
    if (lIndex < 0 || lIndex >= s_Mods.lModCount)
        return 0;
    return &s_Mods.aMods[lIndex];
}

// In safe mode no installed mod is scanned, so the active set is the built-in
// mods alone (docs/modding/builtin.md: they run in safe mode too).
bool ModManagerIsModActive(const SModInfo *pMod)
{
    return pMod && pMod->bActive;
}

int32 ModManagerActiveCount()
{
    return s_Mods.lActiveOrderCount;
}

int32 ModManagerUserCount()
{
    return s_Mods.lModCount - s_Mods.lBuiltinCount;
}

int32 ModManagerUserActiveCount()
{
    int32 lCount = 0;
    for (int32 i = s_Mods.lBuiltinCount; i < s_Mods.lModCount; i++)
        lCount += s_Mods.aMods[i].bActive ? 1 : 0;
    return lCount;
}

bool ModManagerContractsEnabled()
{
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (s_Mods.aMods[i].bActive && s_Mods.aMods[i].bContracts)
            return true;
    }
    return false;
}

int32 ModManagerActiveOrderCount()
{
    return ModManagerActiveCount();
}

const SModInfo *ModManagerActiveOrderGet(int32 lIndex)
{
    if (lIndex < 0 || lIndex >= s_Mods.lActiveOrderCount)
        return 0;
    return &s_Mods.aMods[s_Mods.alActiveOrder[lIndex]];
}

bool ModManagerToggle(int32 lIndex)
{
    if (lIndex < 0 || lIndex >= s_Mods.lModCount)
        return false;
    SModInfo &Mod = s_Mods.aMods[lIndex];
    if (Mod.bError || Mod.bBuiltin)
        return false;
    Mod.bStoredEnabled = Mod.bEnabled = !Mod.bEnabled;
    if (Mod.bHasGamemode && !Mod.bMenuGamemode) {
        if (Mod.bEnabled && !s_Mods.szStoredGamemode[0])
            SDL_strlcpy(s_Mods.szStoredGamemode, Mod.szGamemodeId, sizeof(s_Mods.szStoredGamemode));
        else if (!Mod.bEnabled && SDL_strcasecmp(s_Mods.szStoredGamemode, Mod.szGamemodeId) == 0)
            s_Mods.szStoredGamemode[0] = 0;
        if (Mod.bEnabled && !s_Mods.szActiveGamemode[0])
            SDL_strlcpy(s_Mods.szActiveGamemode, Mod.szGamemodeId, sizeof(s_Mods.szActiveGamemode));
        else if (!Mod.bEnabled && SDL_strcasecmp(s_Mods.szActiveGamemode, Mod.szGamemodeId) == 0)
            s_Mods.szActiveGamemode[0] = 0;
    }
    ValidateActiveGamemode();
    RecomputeActivation();
    ModManagerSave();
    return Mod.bEnabled;
}

static void SwapMods(int32 lA, int32 lB)
{
    SModInfo Temp = s_Mods.aMods[lA];
    s_Mods.aMods[lA] = s_Mods.aMods[lB];
    s_Mods.aMods[lB] = Temp;
    RecomputeActivation();
    ModManagerSave();
}

// The built-in mods stay in front of the installed ones.
bool ModManagerMoveUp(int32 lIndex)
{
    if (lIndex <= s_Mods.lBuiltinCount || lIndex >= s_Mods.lModCount)
        return false;
    SwapMods(lIndex, lIndex - 1);
    return true;
}

bool ModManagerMoveDown(int32 lIndex)
{
    if (lIndex < s_Mods.lBuiltinCount || lIndex + 1 >= s_Mods.lModCount)
        return false;
    SwapMods(lIndex, lIndex + 1);
    return true;
}

void ModManagerDisableAll()
{
    for (int32 i = s_Mods.lBuiltinCount; i < s_Mods.lModCount; i++)
        s_Mods.aMods[i].bStoredEnabled = s_Mods.aMods[i].bEnabled = false;
    s_Mods.szStoredGamemode[0] = 0;
    s_Mods.szActiveGamemode[0] = 0;
    RecomputeActivation();
    ModManagerSave();
}

const SModInfo *ModManagerLauncherMode(int32 lIndex)
{
    const SModInfo *pMod = ModManagerGet(lIndex);
    if (s_Mods.bSafeMode || !pMod || !pMod->bMenuGamemode || !pMod->szLauncherEntry[0] || !GamemodeUsable(*pMod))
        return 0;
    return pMod;
}

const SModInfo *ModManagerMenuGamemode()
{
    if (s_Mods.bSafeMode)
        return 0;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (s_Mods.aMods[i].bMenuGamemode && !s_Mods.aMods[i].szLauncherEntry[0] && GamemodeUsable(s_Mods.aMods[i]))
            return &s_Mods.aMods[i];
    }
    return 0;
}

void ModManagerSetLaunchGamemode(const char *pszId)
{
    if (SDL_strcasecmp(s_Mods.szLaunchGamemode, pszId ? pszId : "") == 0)
        return;
    SDL_strlcpy(s_Mods.szLaunchGamemode, pszId ? pszId : "", sizeof(s_Mods.szLaunchGamemode));
    RecomputeActivation();
}

const char *ModManagerLaunchGamemode()
{
    return s_Mods.szLaunchGamemode;
}

int32 ModManagerGamemodeChoiceCount()
{
    int32 lCount = 1; // 0 = CAMPAIGN
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (GamemodeAvailable(s_Mods.aMods[i]))
            lCount++;
    }
    return lCount;
}

static SModInfo *GamemodeAtChoice(int32 lChoice)
{
    if (lChoice <= 0)
        return 0;
    int32 lIndex = 1;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (GamemodeAvailable(s_Mods.aMods[i])) {
            if (lIndex == lChoice)
                return &s_Mods.aMods[i];
            lIndex++;
        }
    }
    return 0;
}

const char *ModManagerGamemodeChoiceTitle(int32 lChoice)
{
    const SModInfo *pMod = GamemodeAtChoice(lChoice);
    return pMod ? pMod->szGamemodeTitle : "CAMPAIGN";
}

const char *ModManagerGamemodeChoiceId(int32 lChoice)
{
    const SModInfo *pMod = GamemodeAtChoice(lChoice);
    return pMod ? pMod->szGamemodeId : "";
}

int32 ModManagerActiveGamemodeChoice()
{
    if (!s_Mods.szActiveGamemode[0])
        return 0;
    int32 lIndex = 1;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (GamemodeAvailable(s_Mods.aMods[i])) {
            if (SDL_strcasecmp(s_Mods.aMods[i].szGamemodeId, s_Mods.szActiveGamemode) == 0)
                return lIndex;
            lIndex++;
        }
    }
    return 0;
}

void ModManagerSetActiveGamemodeChoice(int32 lChoice)
{
    SModInfo *pMode = GamemodeAtChoice(lChoice);
    const char *pszId = pMode ? pMode->szGamemodeId : "";
    if (pMode && !pMode->bBuiltin)
        pMode->bStoredEnabled = true;
    SDL_strlcpy(s_Mods.szActiveGamemode, pszId, sizeof(s_Mods.szActiveGamemode));
    SDL_strlcpy(s_Mods.szStoredGamemode, pszId, sizeof(s_Mods.szStoredGamemode));
    RecomputeActivation();
    ModManagerSave();
}

// Keep the selection visible in the launcher even if dependencies failed.
const char *ModManagerSelectedGamemodeId()
{
    return s_Mods.szLaunchGamemode[0] ? s_Mods.szLaunchGamemode : s_Mods.szActiveGamemode;
}

const char *ModManagerActiveGamemodeId()
{
    const SModInfo *pMode = ModManagerActiveGamemodeMod();
    return pMode ? pMode->szGamemodeId : "";
}

const SModInfo *ModManagerActiveGamemodeMod()
{
    const char *pszId = ModManagerSelectedGamemodeId();
    if (s_Mods.bSafeMode || !pszId[0])
        return 0;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (s_Mods.aMods[i].bActive && s_Mods.aMods[i].bHasGamemode && SDL_strcasecmp(s_Mods.aMods[i].szGamemodeId, pszId) == 0)
            return &s_Mods.aMods[i];
    }
    return 0;
}

const char *ModManagerSaveFolder()
{
    return s_Mods.bSafeMode ? "" : s_Mods.szSaveFolder;
}

int32 ModManagerLevelCount()
{
    if (s_Mods.bSafeMode)
        return 0;
    int32 lTotal = 0;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (ModManagerIsModActive(&s_Mods.aMods[i]))
            lTotal += s_Mods.aMods[i].lLevelCount;
    }
    return lTotal;
}

const SModLevelDef *ModManagerLevelGet(int32 lIndex)
{
    if (s_Mods.bSafeMode || lIndex < 0)
        return 0;
    int32 lCur = 0;
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (!ModManagerIsModActive(&s_Mods.aMods[i]))
            continue;
        if (lIndex < lCur + s_Mods.aMods[i].lLevelCount)
            return &s_Mods.aMods[i].aLevels[lIndex - lCur];
        lCur += s_Mods.aMods[i].lLevelCount;
    }
    return 0;
}

const SModLevelDef *ModManagerActiveCustomLevel()
{
    if (s_Mods.bSafeMode || !s_Mods.szActiveCustomLevel[0])
        return 0;
    const int32 lCount = ModManagerLevelCount();
    for (int32 i = 0; i < lCount; i++) {
        const SModLevelDef *pLvl = ModManagerLevelGet(i);
        if (pLvl && SDL_strcasecmp(pLvl->szId, s_Mods.szActiveCustomLevel) == 0 &&
            (!s_Mods.szLevelOwner[0] || SDL_strcasecmp(pLvl->szModId, s_Mods.szLevelOwner) == 0))
            return pLvl;
    }
    return 0;
}

// Custom scene archives use disc names and already contain engine-format
// members, including when built from a Steam installation.
bool ModManagerIsCustomSceneFile(const char *pszPath)
{
    const SModLevelDef *pLevel = ModManagerActiveCustomLevel();
    if (!pLevel || (!pLevel->szSceneCode[0] && !pLevel->bRawBaseScene) || !pszPath)
        return false;
    const char *pszName = pszPath;
    const char *pszDir = 0;
    for (const char *p = pszPath; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            pszDir = pszName;
            pszName = p + 1;
        }
    }
    if (pLevel->bRawBaseScene) {
        const char *separator = SDL_strpbrk(pLevel->szBaseScene, "/\\");
        if (!separator || !pszDir)
            return false;
        const size_t dir = separator - pLevel->szBaseScene;
        const size_t pathDir = pszName - pszDir - 1;
        const size_t stem = SDL_strlen(separator + 1);
        if ((pathDir != dir && !(pathDir == 8 && dir > 8)) || SDL_strncasecmp(pszDir, pLevel->szBaseScene, pathDir))
            return false;
        const char *end = SDL_strpbrk(pszName, ".;");
        const size_t len = end ? end - pszName : SDL_strlen(pszName);
        return (len == stem || (len == 8 && stem > 8)) && !SDL_strncasecmp(pszName, separator + 1, len);
    }
    const size_t n = SDL_strlen(pLevel->szSceneCode);
    return pszDir && pszName - pszDir == static_cast<ptrdiff_t>(n + 1) &&
        SDL_strncasecmp(pszDir, pLevel->szSceneCode, n) == 0 &&
        SDL_strncasecmp(pszName, pLevel->szSceneCode, n) == 0 && pszName[n] == '_';
}

void ModManagerSetActiveCustomLevel(const char *pszLevelId, const char *pszModId)
{
    SDL_strlcpy(s_Mods.szLevelOwner, pszModId, sizeof(s_Mods.szLevelOwner));
    if (pszLevelId && pszLevelId[0])
        SDL_strlcpy(s_Mods.szActiveCustomLevel, pszLevelId, sizeof(s_Mods.szActiveCustomLevel));
    else
        s_Mods.szActiveCustomLevel[0] = 0;
}
