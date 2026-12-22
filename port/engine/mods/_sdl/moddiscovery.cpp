#include "engine/mods/_sdl/modinternal.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/portstring.h"
#include "hitman3/levelcontrol/levellinking.h"

using namespace ModInternal;

enum {
    // Directory entries looked at per mods folder.
    MOD_SCAN_MAX_ENTRIES = 256,
    // Campaign slot used for a custom level whose base scene names no mission.
    MOD_LEVEL_DEFAULT_MISSION = 4
};

bool ModIdIsValid(const char *pszId)
{
    if (!pszId || !pszId[0])
        return false;
    size_t lLength = 0;
    for (const char *p = pszId; *p; p++, lLength++) {
        const char c = *p;
        const bool bAlnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (lLength == 0 && !bAlnum)
            return false;
        if (!bAlnum && c != '_' && c != '.' && c != '-')
            return false;
        // No "..", and no trailing '.': Windows drops trailing dots from
        // folder names, so "victim." would share mod_saves/victim/.
        if (c == '.' && (p[1] == '.' || p[1] == 0))
            return false;
        if (lLength >= MOD_ID_MAX_LENGTH)
            return false;
    }
    return true;
}

const char *ModCategoryName(EModCategory eCategory)
{
    switch (eCategory) {
    case MOD_CATEGORY_GAMEMODE:
        return "GAMEMODE";
    case MOD_CATEGORY_UI:
        return "UI";
    case MOD_CATEGORY_ASSETS:
        return "ASSETS";
    case MOD_CATEGORY_SCRIPTS:
        return "SCRIPTS";
    case MOD_CATEGORY_LEVEL:
        return "LEVEL";
    case MOD_CATEGORY_CAMERA:
        return "CAMERA";
    case MOD_CATEGORY_MULTIPLAYER:
        return "MULTIPLAYER";
    default:
        return "GAMEPLAY";
    }
}

void ModInternal::AppendNotice(SModInfo *pMod, const char *pszFormat, const char *pszArg)
{
    char szText[160];
    SDL_snprintf(szText, sizeof(szText), pszFormat, pszArg);
    if (pMod->szNotice[0])
        SDL_strlcat(pMod->szNotice, "; ", sizeof(pMod->szNotice));
    SDL_strlcat(pMod->szNotice, szText, sizeof(pMod->szNotice));
}

static EModCategory ParseCategory(const char *pszCategory, bool bHasGamemode, SModInfo *pMod)
{
    if (pszCategory && pszCategory[0]) {
        static const struct {
            const char *pszName;
            EModCategory eCategory;
        } s_aNames[] = {
            { "gameplay", MOD_CATEGORY_GAMEPLAY },
            { "gamemode", MOD_CATEGORY_GAMEMODE },
            { "ui", MOD_CATEGORY_UI },
            { "assets", MOD_CATEGORY_ASSETS },
            { "scripts", MOD_CATEGORY_SCRIPTS },
            { "level", MOD_CATEGORY_LEVEL },
            { "camera", MOD_CATEGORY_CAMERA },
            { "multiplayer", MOD_CATEGORY_MULTIPLAYER }
        };
        for (size_t i = 0; i < SDL_arraysize(s_aNames); i++) {
            if (SDL_strcasecmp(pszCategory, s_aNames[i].pszName) == 0)
                return s_aNames[i].eCategory;
        }
        AppendNotice(pMod, "Unknown category \"%.40s\", shown as gameplay", pszCategory);
        return MOD_CATEGORY_GAMEPLAY;
    }
    return bHasGamemode ? MOD_CATEGORY_GAMEMODE : MOD_CATEGORY_GAMEPLAY;
}

void ModManagerModsFolder(char *pszPath, size_t lSize)
{
    char szUser[USER_FILE_MAX_PATH];
    UserExternalPath("mods", szUser);
    SDL_strlcpy(pszPath, szUser, lSize);
    SDL_CreateDirectory(pszPath);
}

// The campaign slot of a base scene such as "M02/M02_Main": the row of the
// game's level table whose mission folder it names (the campaign plays the
// missions out of folder order, so M02 is slot 6).
static int32 MissionIndexFromScene(const char *pszBase)
{
    const int32 lRows = static_cast<int32>(SDL_arraysize(ZLevelLinking::s_asLevelname));
    for (int32 i = 0; i < lRows; i++) {
        const char *pszFolder = ZLevelLinking::s_asLevelname[i][0];
        const size_t lLen = SDL_strlen(pszFolder);
        if (lLen && SDL_strncasecmp(pszBase, pszFolder, lLen) == 0 && (pszBase[lLen] == '/' || pszBase[lLen] == 0))
            return i;
    }
    return MOD_LEVEL_DEFAULT_MISSION;
}

static bool ParseManifest(SModPackage *pPackage, SModInfo *pOut, char *pszError, size_t lErrorSize)
{
    SDL_zero(*pOut);
    SDL_strlcpy(pOut->szPath, ModPackageRootPath(pPackage), sizeof(pOut->szPath));
    pOut->bArchive = ModPackageIsArchive(pPackage);
    pOut->lSchemaVersion = MOD_SCHEMA_VERSION;
    size_t lSize = 0;
    if (!ModPackageFileSize(pPackage, "mod.json", &lSize)) {
        SDL_strlcpy(pszError, "No mod.json", lErrorSize);
        return false;
    }
    if (lSize > static_cast<size_t>(MOD_JSON_MAX_FILE_SIZE)) {
        SDL_strlcpy(pszError, "mod.json is larger than 1 MB", lErrorSize);
        return false;
    }
    void *pData = ModPackageReadFile(pPackage, "mod.json", &lSize);
    if (!pData) {
        SDL_strlcpy(pszError, "mod.json could not be read", lErrorSize);
        return false;
    }
    SModJson *pRoot = ModJsonParse(static_cast<const char *>(pData), lSize);
    SDL_free(pData);
    if (!pRoot || pRoot->eType != MOD_JSON_OBJECT) {
        ModJsonFree(pRoot);
        SDL_strlcpy(pszError, "mod.json is not a valid JSON object", lErrorSize);
        return false;
    }
    const char *pszId = ModJsonString(pRoot, "id", "");
    const char *pszName = ModJsonString(pRoot, "name", "");
    SDL_strlcpy(pOut->szId, pszId, sizeof(pOut->szId));
    SDL_strlcpy(pOut->szName, pszName[0] ? pszName : pszId, sizeof(pOut->szName));
    SDL_strlcpy(pOut->szVersion, ModJsonString(pRoot, "version", "0.1.0"), sizeof(pOut->szVersion));
    SDL_strlcpy(pOut->szAuthor, ModJsonString(pRoot, "author", "Unknown"), sizeof(pOut->szAuthor));
    SDL_strlcpy(pOut->szDescription, ModJsonString(pRoot, "description", ""), sizeof(pOut->szDescription));
    if (!pszId[0] || !pszName[0]) {
        ModJsonFree(pRoot);
        SDL_strlcpy(pszError, "mod.json needs an \"id\" and a \"name\"", lErrorSize);
        return false;
    }
    if (!ModIdIsValid(pszId)) {
        ModJsonFree(pRoot);
        SDL_strlcpy(pszError, "Invalid id: use 1-63 of a-z 0-9 _ . - starting with a letter or digit", lErrorSize);
        return false;
    }

    const SModJson *pSchema = ModJsonGet(pRoot, "schema_version");
    if (pSchema) {
        const double dSchema = pSchema->eType == MOD_JSON_NUMBER ? pSchema->fValue : 0.0;
        if (!(dSchema >= 1.0 && dSchema <= 1000000.0) || dSchema != SDL_floor(dSchema)) {
            AppendNotice(pOut, "%s", "schema_version is not a positive integer");
        } else {
            pOut->lSchemaVersion = static_cast<int32>(dSchema);
            if (pOut->lSchemaVersion > MOD_SCHEMA_VERSION) {
                char szVersion[16];
                SDL_snprintf(szVersion, sizeof(szVersion), "%d", pOut->lSchemaVersion);
                AppendNotice(pOut, "Made for a newer mod format (schema %s); some features may not work", szVersion);
            }
        }
    }

    SDL_strlcpy(pOut->szIconPath, ModJsonString(pRoot, "icon", ""), sizeof(pOut->szIconPath));
    const SModJson *pEntry = ModJsonGet(pRoot, "entry");
    if (pEntry && pEntry->eType == MOD_JSON_OBJECT) {
        SDL_strlcpy(pOut->szLauncherEntry, ModJsonString(pEntry, "launcher", ""), sizeof(pOut->szLauncherEntry));
        SDL_strlcpy(pOut->szLuaLibrary, ModJsonString(pEntry, "library", ""), sizeof(pOut->szLuaLibrary));
        SDL_strlcpy(pOut->szLuaEntry, ModJsonString(pEntry, "lua", ""), sizeof(pOut->szLuaEntry));
    } else if (pEntry && pEntry->eType == MOD_JSON_STRING && pEntry->pszValue) {
        SDL_strlcpy(pOut->szLuaEntry, pEntry->pszValue, sizeof(pOut->szLuaEntry));
    }
    if (!pOut->szLuaEntry[0] && ModPackageHasFile(pPackage, "scripts/main.lua"))
        SDL_strlcpy(pOut->szLuaEntry, "scripts/main.lua", sizeof(pOut->szLuaEntry));

    const SModJson *pMode = ModJsonGet(pRoot, "gamemode");
    if (pMode && pMode->eType == MOD_JSON_OBJECT) {
        const char *pszModeId = ModJsonString(pMode, "id", pOut->szId);
        if (!ModIdIsValid(pszModeId)) {
            ModJsonFree(pRoot);
            SDL_strlcpy(pszError, "Invalid gamemode id: use the same rules as the mod id", lErrorSize);
            return false;
        }
        pOut->bHasGamemode = true;
        SDL_strlcpy(pOut->szGamemodeId, pszModeId, sizeof(pOut->szGamemodeId));
        SDL_strlcpy(pOut->szGamemodeTitle, ModJsonString(pMode, "title", pOut->szName), sizeof(pOut->szGamemodeTitle));
        SDL_strlcpy(pOut->szGamemodeSubtitle, ModJsonString(pMode, "subtitle", ""), sizeof(pOut->szGamemodeSubtitle));
        SDL_strlcpy(pOut->szGamemodeStartScene, ModJsonString(pMode, "start_scene", ""), sizeof(pOut->szGamemodeStartScene));
        pOut->bSeparateSave = ModJsonBool(pMode, "separate_save", false);
        pOut->bMenuGamemode = ModJsonBool(pMode, "main_menu", false);
    }
    pOut->eCategory = ParseCategory(ModJsonString(pRoot, "category", ""), pOut->bHasGamemode, pOut);
    pOut->bContracts = ModJsonBool(pRoot, "contracts", false);

    auto readOrder = [&](const char *key, int32 &count, char names[][64]) {
        auto list = ModJsonGet(pRoot, key);
        if (!list || list->eType != MOD_JSON_ARRAY)
            return;
        for (uint32 i = 0; i < list->lCount && count < MOD_MAX_REFS; ++i) {
            auto item = list->ppItems[i];
            if (item->eType == MOD_JSON_STRING && ModIdIsValid(item->pszValue))
                SDL_strlcpy(names[count++], item->pszValue, 64);
        }
    };
    readOrder("optional_dependencies", pOut->lOptionalCount, pOut->aszOptional);
    readOrder("load_before", pOut->lBeforeCount, pOut->aszBefore);
    readOrder("load_after", pOut->lAfterCount, pOut->aszAfter);
    const SModJson *pDeps = ModJsonGet(pRoot, "dependencies");
    if (pDeps && pDeps->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pDeps->lCount && pOut->lDependencyCount < MOD_MAX_REFS; i++) {
            const SModJson *pItem = pDeps->ppItems[i];
            const char *pszDep = 0;
            if (pItem->eType == MOD_JSON_STRING)
                pszDep = pItem->pszValue;
            else if (pItem->eType == MOD_JSON_OBJECT)
                pszDep = ModJsonString(pItem, "id", "");
            if (pszDep && pszDep[0])
                SDL_strlcpy(pOut->aszDependencies[pOut->lDependencyCount++], pszDep, sizeof(pOut->aszDependencies[0]));
        }
    }
    const SModJson *pConflicts = ModJsonGet(pRoot, "conflicts");
    if (pConflicts && pConflicts->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pConflicts->lCount && pOut->lConflictCount < MOD_MAX_REFS; i++) {
            const SModJson *pItem = pConflicts->ppItems[i];
            if (pItem->eType == MOD_JSON_STRING && pItem->pszValue && pItem->pszValue[0])
                SDL_strlcpy(pOut->aszConflicts[pOut->lConflictCount++], pItem->pszValue, sizeof(pOut->aszConflicts[0]));
        }
    }

    // Optional per-mod settings schema ("settings": [ { key, label, type, default, min, max, step, choices, max_length, help } ]).
    const SModJson *pSettings = ModJsonGet(pRoot, "settings");
    if (pSettings && pSettings->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pSettings->lCount && pOut->lSettingCount < MOD_MAX_SETTINGS; i++) {
            const SModJson *pItem = pSettings->ppItems[i];
            if (!pItem || pItem->eType != MOD_JSON_OBJECT)
                continue;
            const char *pszKey = ModJsonString(pItem, "key", "");
            if (!pszKey[0])
                continue;
            ParseSetting(pItem, pOut->aSettings[pOut->lSettingCount++], pszKey, pOut);
        }
    }
    ParseBindings(ModJsonGet(pRoot, "bindings"), pOut);
    // "toggle": the bool setting, or the array of them, that turns a built-in
    // mod off when none is on.
    const SModJson *pToggle = ModJsonGet(pRoot, "toggle");
    if (pToggle && pToggle->eType == MOD_JSON_STRING && pToggle->pszValue[0]) {
        SDL_strlcpy(pOut->aszToggles[pOut->lToggleCount++], pToggle->pszValue, sizeof(pOut->aszToggles[0]));
    } else if (pToggle && pToggle->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pToggle->lCount && pOut->lToggleCount < MOD_MAX_TOGGLES; i++) {
            const SModJson *pItem = pToggle->ppItems[i];
            if (pItem->eType == MOD_JSON_STRING && pItem->pszValue[0])
                SDL_strlcpy(pOut->aszToggles[pOut->lToggleCount++], pItem->pszValue, sizeof(pOut->aszToggles[0]));
        }
    }

    // Each level belongs to this package. No search across other enabled mods.
    const SModJson *pLevels = ModJsonGet(pRoot, "levels");
    if (pLevels && pLevels->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pLevels->lCount && pOut->lLevelCount < MOD_MAX_LEVELS; i++) {
            const SModJson *pItem = pLevels->ppItems[i];
            if (!pItem || pItem->eType != MOD_JSON_OBJECT)
                continue;
            const char *pszLvlId = ModJsonString(pItem, "id", "");
            const char *pszTitle = ModJsonString(pItem, "title", "");
            const char *pszBase = ModJsonString(pItem, "base_scene", "");
            const char *pszWorld = ModJsonString(pItem, "world", "");
            const char *pszMission = ModJsonString(pItem, "mission", "");
            char szWorld[sizeof(SModLevelDef::szWorld)] = {};
            char szMission[sizeof(SModLevelDef::szMission)] = {};
            if (!ModIdIsValid(pszLvlId) || !pszTitle[0] || (!pszBase[0] && !pszWorld[0]))
                continue;
            bool duplicate = false;
            for (int32 j = 0; j < pOut->lLevelCount; ++j)
                duplicate |= SDL_strcasecmp(pOut->aLevels[j].szId, pszLvlId) == 0;
            if (duplicate) {
                AppendNotice(pOut, "Duplicate level id %s", pszLvlId);
                continue;
            }
            if (pszWorld[0] && (pszBase[0] || ModJsonGet(pItem, "scene_code") || ModJsonGet(pItem, "mission_slot") || ModJsonGet(pItem, "recipe") || !ModPackageNormalizePath(pszWorld, szWorld, sizeof(szWorld)) || !SDL_strrchr(szWorld, '.') || SDL_strcasecmp(SDL_strrchr(szWorld, '.'), ".glb") || !SDL_strrchr(pszMission, '.') || SDL_strcasecmp(SDL_strrchr(pszMission, '.'), ".lua") || !ModPackageHasFile(pPackage, szWorld) || !ModPackageNormalizePath(pszMission, szMission, sizeof(szMission)) || !ModPackageHasFile(pPackage, szMission))) {
                AppendNotice(pOut, "Invalid world or mission file for %s", pszLvlId);
                continue;
            }
            if (!pszWorld[0] && ModJsonString(pItem, "recipe", "")[0] && !ModPackageHasPrefix(pPackage, "raw/SCENES")) {
                AppendNotice(pOut, "Legacy recipe %s needs a world entry", pszLvlId);
                continue;
            }
            SModLevelDef &Lvl = pOut->aLevels[pOut->lLevelCount++];
            SDL_zero(Lvl);
            SDL_strlcpy(Lvl.szId, pszLvlId, sizeof(Lvl.szId));
            SDL_strlcpy(Lvl.szTitle, pszTitle, sizeof(Lvl.szTitle));
            SDL_strlcpy(Lvl.szWorld, szWorld, sizeof(Lvl.szWorld));
            SDL_strlcpy(Lvl.szBaseScene, szWorld[0] ? "OBM/OBM_Main" : pszBase, sizeof(Lvl.szBaseScene));
            SDL_strlcpy(Lvl.szBriefing, ModJsonString(pItem, "briefing", ""), sizeof(Lvl.szBriefing));
            SDL_strlcpy(Lvl.szModId, pOut->szId, sizeof(Lvl.szModId));
            const char *pszPicture = ModJsonString(pItem, "picture", "");
            if (pszPicture[0] && (!ModPackageNormalizePath(pszPicture, Lvl.szPicture, sizeof(Lvl.szPicture)) || !ModPackageHasFile(pPackage, Lvl.szPicture))) {
                AppendNotice(pOut, "Missing picture for %s", pszLvlId);
                Lvl.szPicture[0] = 0;
            }
            SDL_strlcpy(Lvl.szMission, szWorld[0] ? szMission : pszMission, sizeof(Lvl.szMission));
            if (szWorld[0])
                continue;
            // "scene_code": the level's own row of scene names; "mission_slot"
            // ("M01") the campaign slot it plays in, which a scene code hides.
            const char *pszCode = ModJsonString(pItem, "scene_code", "");
            if (SDL_strlen(pszCode) < sizeof(Lvl.szSceneCode))
                SDL_strlcpy(Lvl.szSceneCode, pszCode, sizeof(Lvl.szSceneCode));
            // build_scene.py can supply a disc-format archive without a mission
            // row. A level referring to a stock PC scene still needs conversion.
            const char *separator = SDL_strpbrk(Lvl.szBaseScene, "/\\");
            if (!Lvl.szSceneCode[0] && separator && separator[1]) {
                char path[64];
                SDL_snprintf(path, sizeof(path), "raw/SCENES/%.*s/%.8s.ZIP",
                    SDL_min(8, static_cast<int>(separator - Lvl.szBaseScene)), Lvl.szBaseScene, separator + 1);
                SDL_strupr(path + 4);
                Lvl.bRawBaseScene = ModPackageHasFile(pPackage, path);
            }
            const char *pszSlot = ModJsonString(pItem, "mission_slot", "");
            Lvl.lMissionIndex = MissionIndexFromScene(pszSlot[0] ? pszSlot : pszBase);
        }
    }
    ModJsonFree(pRoot);
    return true;
}

static bool HasPackagePath(const char *pszPath)
{
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        if (SDL_strcmp(s_Mods.aMods[i].szPath, pszPath) == 0)
            return true;
    }
    return false;
}

// Lists a package that cannot be used, with the reason, so its card says why.
static void AddErrorEntry(SModInfo &Info, const char *pszPath, const char *pszReason)
{
    if (s_Mods.lModCount >= MOD_MAX_COUNT)
        return;
    Info.bError = true;
    Info.bEnabled = false;
    Info.pPackage = 0;
    Info.lSettingCount = 0;
    Info.lLevelCount = 0;
    Info.bHasGamemode = false;
    SDL_strlcpy(Info.szPath, pszPath, sizeof(Info.szPath));
    if (!Info.szName[0])
        SDL_strlcpy(Info.szName, PortHostBaseName(pszPath), sizeof(Info.szName));
    SDL_snprintf(Info.szNotice, sizeof(Info.szNotice), "Not loaded: %s", pszReason);
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "mods: %s: %s", pszPath, pszReason);
    s_Mods.aMods[s_Mods.lModCount++] = Info;
}

static void TryLoadCandidate(const char *pszPath, bool bArchiveName)
{
    if (s_Mods.lModCount >= MOD_MAX_COUNT || HasPackagePath(pszPath))
        return;
    SModInfo Info;
    SDL_zero(Info);
    SModPackage *pPackage = ModPackageOpen(pszPath);
    if (!pPackage) {
        if (bArchiveName)
            AddErrorEntry(Info, pszPath, "not a readable zip archive");
        return;
    }
    char szError[128] = "";
    if (!ParseManifest(pPackage, &Info, szError, sizeof(szError))) {
        const bool bHasManifest = ModPackageHasFile(pPackage, "mod.json");
        ModPackageClose(pPackage);
        // A folder without mod.json is not a mod; anything else that looks
        // like one is listed with the reason.
        if (bHasManifest || bArchiveName)
            AddErrorEntry(Info, pszPath, szError);
        return;
    }
    if (FindModIndex(Info.szId) >= 0) {
        ModPackageClose(pPackage);
        // The player's own copy of a bundled mod wins, without a warning.
        if (s_Mods.bScanningBundled)
            return;
        char szReason[128];
        SDL_snprintf(szReason, sizeof(szReason), "another package already uses the id %s", Info.szId);
        AddErrorEntry(Info, pszPath, szReason);
        return;
    }
    // A mode has exactly one owner, with the same discovery precedence as package IDs.
    if (Info.bHasGamemode) {
        for (int32 i = 0; i < s_Mods.lModCount; i++) {
            const SModInfo &Owner = s_Mods.aMods[i];
            if (Owner.bHasGamemode && SDL_strcasecmp(Owner.szGamemodeId, Info.szGamemodeId) == 0) {
                char szReason[160];
                SDL_snprintf(szReason, sizeof(szReason), "gamemode %s already belongs to %s", Info.szGamemodeId, Owner.szId);
                ModPackageClose(pPackage);
                AddErrorEntry(Info, pszPath, szReason);
                return;
            }
        }
    }
    Info.pPackage = pPackage;
    Info.bBuiltin = s_Mods.bScanningBuiltin;
    Info.bBundled = s_Mods.bScanningBundled;
    LoadModSettings(&Info);
    s_Mods.aMods[s_Mods.lModCount++] = Info;
}

struct SModScanList {
    char *apszNames[MOD_SCAN_MAX_ENTRIES];
    int32 lCount;
};

static SDL_EnumerationResult SDLCALL CollectDirectoryEntry(void *pUser, const char *, const char *pszName)
{
    SModScanList *pList = static_cast<SModScanList *>(pUser);
    if (!pszName || pszName[0] == '.')
        return SDL_ENUM_CONTINUE;
    if (pList->lCount >= MOD_SCAN_MAX_ENTRIES)
        return SDL_ENUM_SUCCESS;
    char *pszCopy = SDL_strdup(pszName);
    if (pszCopy)
        pList->apszNames[pList->lCount++] = pszCopy;
    return SDL_ENUM_CONTINUE;
}

static int SDLCALL CompareNames(const void *pA, const void *pB)
{
    const char *pszA = *static_cast<char *const *>(pA);
    const char *pszB = *static_cast<char *const *>(pB);
    const int lFolded = SDL_strcasecmp(pszA, pszB);
    return lFolded ? lFolded : SDL_strcmp(pszA, pszB);
}

// Whether pszName is one of the folders a release lists in its shipped.txt
// (one name a line) in builtin_mods or bundled_mods. A release unpacked over
// an older one leaves the folders it dropped or moved, which would load in
// place of what it ships: v0.1.5's builtin_mods/randomiser, the old gamemode,
// took the id of v0.1.6's bundled_mods/randomiser. Without a list (a
// development build reads the source tree) every folder is shipped.
static bool IsShippedFolder(const char *pszList, const char *pszName)
{
    if (!pszList)
        return true;
    const size_t lName = SDL_strlen(pszName);
    for (const char *pszLine = pszList; *pszLine;) {
        const char *pszEnd = pszLine;
        while (*pszEnd && *pszEnd != '\n' && *pszEnd != '\r')
            pszEnd++;
        if (static_cast<size_t>(pszEnd - pszLine) == lName && SDL_strncasecmp(pszLine, pszName, lName) == 0)
            return true;
        pszLine = pszEnd;
        while (*pszLine == '\n' || *pszLine == '\r')
            pszLine++;
    }
    return false;
}

// Loads the folder's mods in name order, so which of two packages with the
// same id loads does not depend on the file system's listing order. With
// bShipped (builtin_mods, bundled_mods), only the folders its shipped.txt
// lists.
static void ScanModsDirectory(const char *pszDir, bool bShipped = false)
{
    if (!pszDir || !pszDir[0])
        return;
    SDL_PathInfo Info;
    if (!SDL_GetPathInfo(pszDir, &Info) || Info.type != SDL_PATHTYPE_DIRECTORY)
        return;
    SModScanList *pList = static_cast<SModScanList *>(SDL_calloc(1, sizeof(SModScanList)));
    if (!pList)
        return;
    SDL_EnumerateDirectory(pszDir, CollectDirectoryEntry, pList);
    SDL_qsort(pList->apszNames, static_cast<size_t>(pList->lCount), sizeof(pList->apszNames[0]), CompareNames);
    const size_t lDir = SDL_strlen(pszDir);
    const bool bSlash = lDir > 0 && (pszDir[lDir - 1] == '/' || pszDir[lDir - 1] == '\\');
    char *pszShipped = 0;
    if (bShipped) {
        char szList[USER_FILE_MAX_PATH];
        SDL_snprintf(szList, sizeof(szList), bSlash ? "%sshipped.txt" : "%s/shipped.txt", pszDir);
        pszShipped = static_cast<char *>(SDL_LoadFile(szList, 0));
    }
    for (int32 i = 0; i < pList->lCount; i++) {
        const char *pszName = pList->apszNames[i];
        char szFull[USER_FILE_MAX_PATH];
        const int lWritten = SDL_snprintf(szFull, sizeof(szFull), bSlash ? "%s%s" : "%s/%s", pszDir, pszName);
        SDL_PathInfo Entry;
        if (lWritten > 0 && static_cast<size_t>(lWritten) < sizeof(szFull) && SDL_GetPathInfo(szFull, &Entry)) {
            if (Entry.type == SDL_PATHTYPE_DIRECTORY && !IsShippedFolder(pszShipped, pszName))
                SDL_Log("mods: %s is not in this version's shipped.txt (left by an older one?), not loaded", szFull);
            else if (Entry.type == SDL_PATHTYPE_DIRECTORY)
                TryLoadCandidate(szFull, false);
            else if (Entry.type == SDL_PATHTYPE_FILE &&
                (PortEndsWithNoCase(pszName, ".zip") || PortEndsWithNoCase(pszName, ".obmod")))
                TryLoadCandidate(szFull, true);
        }
        SDL_free(pList->apszNames[i]);
    }
    SDL_free(pszShipped);
    SDL_free(pList);
}

static bool SameDirectoryPath(const char *pszA, const char *pszB)
{
    if (!pszA || !pszB)
        return false;
    char szA[USER_FILE_MAX_PATH];
    char szB[USER_FILE_MAX_PATH];
    SDL_strlcpy(szA, pszA, sizeof(szA));
    SDL_strlcpy(szB, pszB, sizeof(szB));
    for (char *p = szA; *p; p++) {
        if (*p == '\\')
            *p = '/';
    }
    for (char *p = szB; *p; p++) {
        if (*p == '\\')
            *p = '/';
    }
    size_t lA = SDL_strlen(szA);
    size_t lB = SDL_strlen(szB);
    while (lA > 1 && szA[lA - 1] == '/')
        szA[--lA] = 0;
    while (lB > 1 && szB[lB - 1] == '/')
        szB[--lB] = 0;
    return SDL_strcasecmp(szA, szB) == 0;
}

void ModInternal::ClearPackages()
{
    for (int32 i = 0; i < s_Mods.lModCount; i++) {
        ModPackageClose(s_Mods.aMods[i].pPackage);
        s_Mods.aMods[i].pPackage = 0;
    }
    s_Mods.lModCount = 0;
    s_Mods.lBuiltinCount = 0;
    s_Mods.lActiveOrderCount = 0;
    s_Mods.szSaveFolder[0] = 0;
    InvalidateVfsCache();
}

// A folder of mods shipped with the port (pszName: "builtin_mods" or
// "bundled_mods"), found once into pszFolder: the environment variable, or
// beside the executable in a release (a macOS bundle: in Resources, which
// SDL_GetBasePath names); a development build reads the source tree's.
static const char *ShippedModsFolder(char *pszFolder, size_t lSize, const char *pszName, const char *pszEnvName)
{
    if (pszFolder[0])
        return pszFolder;
    const char *pszEnv = SDL_getenv(pszEnvName);
    if (pszEnv && pszEnv[0]) {
        SDL_strlcpy(pszFolder, pszEnv, lSize);
        return pszFolder;
    }
#if defined(SDL_PLATFORM_ANDROID)
    const char *pszBase = SDL_GetAndroidInternalStoragePath();
#else
    const char *pszBase = SDL_GetBasePath();
#endif
    if (pszBase) {
        char szBeside[USER_FILE_MAX_PATH];
        SDL_snprintf(szBeside, sizeof(szBeside), "%s/%s", pszBase, pszName);
        SDL_PathInfo Info;
        if (SDL_GetPathInfo(szBeside, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY) {
            SDL_strlcpy(pszFolder, szBeside, lSize);
            return pszFolder;
        }
#if defined(OPENBLOOD_DEV_BUILTIN_MODS)
        // Development build under build/port/<target>/: check the source tree relatively
        // without baking any host filesystem path into the binary.
        SDL_snprintf(szBeside, sizeof(szBeside), "%s/../../../port/%s", pszBase, pszName);
        if (SDL_GetPathInfo(szBeside, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY) {
            SDL_strlcpy(pszFolder, szBeside, lSize);
            return pszFolder;
        }
#endif
    }
#if defined(OPENBLOOD_DEV_BUILTIN_MODS)
    {
        char szTree[USER_FILE_MAX_PATH];
        SDL_snprintf(szTree, sizeof(szTree), "port/%s", pszName);
        SDL_PathInfo Info;
        if (SDL_GetPathInfo(szTree, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY) {
            SDL_strlcpy(pszFolder, szTree, lSize);
            return pszFolder;
        }
    }
#endif
    return pszFolder;
}

const char *ModManagerBuiltinFolder()
{
    return ShippedModsFolder(s_Mods.szBuiltinFolder, sizeof(s_Mods.szBuiltinFolder), "builtin_mods", "OPENBLOOD_BUILTIN_MODS_DIR");
}

const char *ModManagerBundledFolder()
{
    return ShippedModsFolder(s_Mods.szBundledFolder, sizeof(s_Mods.szBundledFolder), "bundled_mods", "OPENBLOOD_BUNDLED_MODS_DIR");
}

void ModInternal::DiscoverPackages(const char *overrideDir)
{
    // The built-in mods are part of the port: always first, also in safe mode.
    s_Mods.bScanningBuiltin = true;
    ScanModsDirectory(ModManagerBuiltinFolder(), true);
    s_Mods.bScanningBuiltin = false;
    s_Mods.lBuiltinCount = s_Mods.lModCount;
    if (s_Mods.bSafeMode) {
        // Safe mode is the way out of a mod that breaks the game, so nothing
        // of any installed mod is opened or parsed.
        SDL_Log("mods: safe mode, mods folders not scanned");
        return;
    }
    // 1. Optional CLI/env override directory.
    if (overrideDir[0])
        ScanModsDirectory(overrideDir);
    const char *pszEnvDir = SDL_getenv("OPENBLOOD_MODS_DIR");
    if (pszEnvDir && pszEnvDir[0] && !SameDirectoryPath(pszEnvDir, overrideDir))
        ScanModsDirectory(pszEnvDir);
    // 2. Primary user mods folder (<root>/mods).
    char szUserMods[USER_FILE_MAX_PATH];
    ModManagerModsFolder(szUserMods, sizeof(szUserMods));
    ScanModsDirectory(szUserMods);
    // 3. A mods folder next to the executable (if different from <root>/mods).
    const char *pszBase = SDL_GetBasePath();
    if (pszBase) {
        char szLocalMods[USER_FILE_MAX_PATH];
        SDL_snprintf(szLocalMods, sizeof(szLocalMods), "%smods", pszBase);
        if (!SameDirectoryPath(szLocalMods, szUserMods))
            ScanModsDirectory(szLocalMods);
    }
    // 4. The mods shipped with the port, last so an installed copy wins.
    s_Mods.bScanningBundled = true;
    ScanModsDirectory(ModManagerBundledFolder(), true);
    s_Mods.bScanningBundled = false;
}
