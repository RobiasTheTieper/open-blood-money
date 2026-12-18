#include "hitman3/gui/_sdl/saveinternal.h"
#include "engine/system/_sdl/pczip.h"
#include "engine/system/_sdl/settingssdl.h"
#if defined(__APPLE__)
#include "mobile/filepicker.h"
#endif
#include "hitman3/levelcontrol/levellinking.h"
#include "engine/mods/_sdl/modmanager.h"

namespace SaveStorage {

static const char PROFILE_SUFFIX[] = ".obmprofile.json";

// --- Path helpers ---

void SaveRootDir(char *pszDir, size_t lDirSize)
{
    char szRoot[USER_FILE_MAX_PATH];
#if defined(SDL_PLATFORM_IOS)
    if (IosSharedPath(Settings().szSaveDirectory))
        SDL_snprintf(szRoot, sizeof(szRoot), "%s/", Settings().szSaveDirectory);
    else
#endif
        UserSaveRootDir(szRoot);
    const char *pszModSave = ModManagerSaveFolder();
    if (pszModSave && pszModSave[0]) {
        SDL_snprintf(pszDir, lDirSize, "%s%s", szRoot, pszModSave);
    } else {
        SDL_strlcpy(pszDir, szRoot, lDirSize);
    }
    const size_t lLen = SDL_strlen(pszDir);
    if (lLen > 0 && pszDir[lLen - 1] != '/' && lLen + 1 < lDirSize) {
        pszDir[lLen] = '/';
        pszDir[lLen + 1] = 0;
    }
    if (Xbox360Source(Settings().szPcInstallPath))
        SDL_strlcat(pszDir, "xbox360/", lDirSize);
}

static void SanitizeProfileName(const char *pszName, char *pszOut, size_t lOutSize)
{
    if (!pszName)
        pszName = "";
    while (*pszName == ' ' || *pszName == '\t')
        pszName++;
    size_t lOut = 0;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(pszName); *p && lOut + 1 < lOutSize; p++) {
        unsigned char c = *p;
        if (c < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?' || c == '*')
            c = '_';
        pszOut[lOut++] = static_cast<char>(c);
    }
    while (lOut > 0 && (pszOut[lOut - 1] == ' ' || pszOut[lOut - 1] == '.' || pszOut[lOut - 1] == '\t'))
        lOut--;
    pszOut[lOut] = 0;
    if (lOut == 0)
        SDL_strlcpy(pszOut, "profile", lOutSize);
}

bool ProfileNamesCollide(const char *pszA, const char *pszB)
{
    char szSafeA[OBM_PROFILE_NAME_MAX];
    char szSafeB[OBM_PROFILE_NAME_MAX];
    SanitizeProfileName(pszA, szSafeA, sizeof(szSafeA));
    SanitizeProfileName(pszB, szSafeB, sizeof(szSafeB));
    return SDL_strcasecmp(szSafeA, szSafeB) == 0;
}

// Keep legacy anonymous saves and their backups in place. If one already
// occupies the campaign filename, remember the alternate path across restarts.
static const char QUICK_FILE[] = "quicksave.obmquick.json";
static const char QUICK_CAMPAIGN[] = "quicksave.obmcampaign.json";

static bool ProfileOrBackupExists(const char *path)
{
#if defined(SDL_PLATFORM_IOS)
    if (IosSharedPath(path)) {
        bool missing = false;
        ModJsonFree(LoadProfileDocWithBackup(path, &missing));
        return !missing;
    }
#endif
    char backup[USER_FILE_MAX_PATH];
    return SDL_GetPathInfo(path, nullptr) || (ProfileBackupPath(path, backup, sizeof(backup)) && SDL_GetPathInfo(backup, nullptr));
}

static bool LegacyStandalone(const char *path)
{
    SModJson *old = LoadProfileDocWithBackup(path);
    const bool standalone = old && QuickSaveOnly(old);
    ModJsonFree(old);
    return standalone;
}

void SaveProfilePath(const char *pszProfileName, char *pszPath, size_t lPathSize)
{
    char szDir[USER_FILE_MAX_PATH];
    SaveRootDir(szDir, sizeof(szDir));
    char szSafe[OBM_PROFILE_NAME_MAX];
    SanitizeProfileName(pszProfileName, szSafe, sizeof(szSafe));
    SDL_snprintf(pszPath, lPathSize, "%s%s%s", szDir, szSafe, PROFILE_SUFFIX);
    if (!SDL_strcasecmp(szSafe, STANDALONE_PROFILE)) {
        char alternate[USER_FILE_MAX_PATH];
        SDL_snprintf(alternate, sizeof(alternate), "%s%s", szDir, QUICK_CAMPAIGN);
        if (ProfileOrBackupExists(alternate) || LegacyStandalone(pszPath))
            SDL_strlcpy(pszPath, alternate, lPathSize);
    }
}

void StandalonePath(char *path, size_t size)
{
    char dir[USER_FILE_MAX_PATH];
    SaveRootDir(dir, sizeof(dir));
    SDL_snprintf(path, size, "%s%s", dir, QUICK_FILE);
    if (ProfileOrBackupExists(path))
        return;
    char legacy[USER_FILE_MAX_PATH];
    SDL_snprintf(legacy, sizeof(legacy), "%s%s%s", dir, STANDALONE_PROFILE, PROFILE_SUFFIX);
    if (LegacyStandalone(legacy))
        SDL_strlcpy(path, legacy, size);
}

static bool EndsWithProfileSuffix(const char *pszName)
{
    const size_t lLen = SDL_strlen(pszName);
    const size_t lSuffix = sizeof(PROFILE_SUFFIX) - 1;
    return lLen > lSuffix && SDL_strcasecmp(pszName + lLen - lSuffix, PROFILE_SUFFIX) == 0;
}

// Writes the profile header into pszPath, keeping the save slots and quicksave
// already stored there.
bool WriteProfileFile(const char *pszPath, const sProfileHeader &P)
{
    bool bRecoveredFromBackup = false;
    SModJson *pDoc = LoadOrCreateProfileDoc(pszPath, P.sProfileName, &bRecoveredFromBackup);
    if (!pDoc)
        return false;
    WriteProfileHeaderFields(pDoc, P);
    AddMissingSaveEntries(pDoc);
    const bool bOk = WriteJsonAtomic(pszPath, pDoc, !bRecoveredFromBackup);
    ModJsonFree(pDoc);
    return bOk;
}

// --- Profile scanning ---

static SDL_EnumerationResult SDLCALL CollectProfileFile(void *pUser, const char *, const char *pszName)
{
    SScanProfiles *pList = static_cast<SScanProfiles *>(pUser);
    // A backup can recover a selected profile, but is never a separate
    // launcher entry after the player moves or deletes the primary.
    if (!pszName || (!EndsWithProfileSuffix(pszName) && SDL_strcasecmp(pszName, QUICK_FILE) && SDL_strcasecmp(pszName, QUICK_CAMPAIGN)))
        return SDL_ENUM_CONTINUE;
    if (pList->lCount >= OBM_MAX_PROFILES)
        return SDL_ENUM_SUCCESS;
    char *pszCopy = SDL_strdup(pszName);
    if (pszCopy)
        pList->apszNames[pList->lCount++] = pszCopy;
    return SDL_ENUM_CONTINUE;
}

static int SDLCALL CompareProfileNames(const void *pA, const void *pB)
{
    const char *pszA = *static_cast<char *const *>(pA);
    const char *pszB = *static_cast<char *const *>(pB);
    const int lFold = SDL_strcasecmp(pszA, pszB);
    return lFold ? lFold : SDL_strcmp(pszA, pszB);
}

void ScanProfileFiles(const char *szDir, SScanProfiles &Scan)
{
    SDL_zero(Scan);
#if defined(SDL_PLATFORM_IOS)
    if (IosSharedPath(szDir))
        IosListProfiles(szDir, CollectProfileFile, &Scan);
    else
#endif
        // A directory that cannot be listed would otherwise read as "no
        // profiles" with nothing in the log to say why.
        if (!SDL_EnumerateDirectory(szDir, CollectProfileFile, &Scan) && SDL_GetPathInfo(szDir, 0))
            SDL_Log("save: cannot list profiles in %s: %s", szDir, SDL_GetError());
    if (Scan.lCount > 1)
        SDL_qsort(Scan.apszNames, static_cast<size_t>(Scan.lCount), sizeof(Scan.apszNames[0]), CompareProfileNames);
}

// Standalone Quick Play slots and quicksaves cannot start a campaign.
bool QuickSaveOnly(const SModJson *pDoc)
{
    return !ModJsonGet(pDoc, "difficulties") &&
        SDL_strcmp(ModJsonString(pDoc, "profile_name", ""), STANDALONE_PROFILE) == 0;
}

} // namespace SaveStorage

using namespace SaveStorage;

int32 SaveProfileList(SObmProfileSummary *pOut, int32 lMaxCount)
{
    char szDir[USER_FILE_MAX_PATH];
    SaveRootDir(szDir, sizeof(szDir));
    SScanProfiles Scan;
    ScanProfileFiles(szDir, Scan);
    int32 lWritten = 0;
    for (int32 i = 0; i < Scan.lCount; i++) {
        if (pOut && lWritten < lMaxCount) {
            SObmProfileSummary &S = pOut[lWritten];
            SDL_zero(S);
            SDL_snprintf(S.szFilePath, sizeof(S.szFilePath), "%s%s", szDir, Scan.apszNames[i]);
            sProfileHeader Header;
            SModJson *pDoc = LoadProfileHeaderWithBackup(S.szFilePath, &Header);
            if (pDoc) {
                SDL_strlcpy(S.szName, Header.sProfileName, sizeof(S.szName));
                S.lDifficulty = Header.lDifficulty;
                const sHeader &H = Header.aHeaders[SDL_clamp(Header.lDifficulty, 0, OBM_DIFFICULTY_COUNT - 1)];
                S.lCurrentLevel = H.lCurrentLevel;
                S.lMoney = H.lMoney;
                const SModJson *pSaves = ModJsonGet(pDoc, "saves");
                if (pSaves && pSaves->eType == MOD_JSON_ARRAY) {
                    for (uint32 k = 0; k < pSaves->lCount && k < static_cast<uint32>(OBM_SAVE_SLOTS); k++) {
                        if (pSaves->ppItems[k] && pSaves->ppItems[k]->eType == MOD_JSON_OBJECT)
                            S.lSaveSlotsUsed++;
                    }
                }
                const SModJson *pQuick = ModJsonGet(pDoc, "quicksave");
                S.bHasQuickSave = pQuick && pQuick->eType == MOD_JSON_OBJECT;
                S.bQuickSaveOnly = QuickSaveOnly(pDoc);
                S.bCorrupt = false;
            } else {
                // Strip suffix for display of corrupt entry.
                size_t lBase = EndsWithProfileSuffix(Scan.apszNames[i]) ? SDL_strlen(Scan.apszNames[i]) - (sizeof(PROFILE_SUFFIX) - 1) : SDL_strlen(STANDALONE_PROFILE);
                if (lBase >= sizeof(S.szName))
                    lBase = sizeof(S.szName) - 1;
                SDL_memcpy(S.szName, Scan.apszNames[i], lBase);
                S.szName[lBase] = 0;
                S.bCorrupt = true;
            }
            ModJsonFree(pDoc);
            lWritten++;
        }
        SDL_free(Scan.apszNames[i]);
    }
    return lWritten;
}

bool SaveProfileLoadByName(const char *pszProfileName, sProfileHeader *pHeader)
{
    if (!pszProfileName || !pszProfileName[0] || !pHeader)
        return false;
    char szPath[USER_FILE_MAX_PATH];
    SaveProfilePath(pszProfileName, szPath, sizeof(szPath));
    SModJson *pDoc = LoadProfileHeaderWithBackup(szPath, pHeader);
    const bool bOk = pDoc && !QuickSaveOnly(pDoc) && ProfileNamesCollide(pszProfileName, pHeader->sProfileName);
    ModJsonFree(pDoc);
    return bOk;
}

bool SaveProfileWriteHeader(const sProfileHeader *pHeader)
{
    if (!pHeader || !pHeader->sProfileName[0])
        return false;
    char szPath[USER_FILE_MAX_PATH];
    SaveProfilePath(pHeader->sProfileName, szPath, sizeof(szPath));
    return WriteProfileFile(szPath, *pHeader);
}

bool SaveProfileImport(const sProfileHeader *pHeader, char *pszName, size_t lNameSize, const char **ppszError)
{
    const char *pszDummy = 0;
    const char **ppszWhy = ppszError ? ppszError : &pszDummy;
    *ppszWhy = 0;
    if (!pHeader || !pHeader->sProfileName[0]) {
        *ppszWhy = "The save has no profile name.";
        return false;
    }
    SObmProfileSummary aList[OBM_MAX_PROFILES];
    const int32 lCount = SaveProfileList(aList, OBM_MAX_PROFILES);
    if (lCount >= OBM_MAX_PROFILES) {
        *ppszWhy = "There are already 32 profiles.";
        return false;
    }
    sProfileHeader P = *pHeader;
    char szBase[OBM_PROFILE_NAME_MAX];
    SDL_strlcpy(szBase, pHeader->sProfileName, sizeof(szBase));
    // The profile's own name, or "<name> (2)", "(3)" ... when a profile has it.
    for (int32 n = 1; n < 100; n++) {
        if (n == 1)
            SDL_strlcpy(P.sProfileName, szBase, sizeof(P.sProfileName));
        else
            SDL_snprintf(P.sProfileName, sizeof(P.sProfileName), "%.*s (%d)", static_cast<int>(sizeof(P.sProfileName) - 8), szBase,
                static_cast<int>(n));
        bool bTaken = false;
        for (int32 i = 0; i < lCount && !bTaken; i++)
            bTaken = !aList[i].bQuickSaveOnly && ProfileNamesCollide(aList[i].szName, P.sProfileName);
        char szPath[USER_FILE_MAX_PATH];
        SaveProfilePath(P.sProfileName, szPath, sizeof(szPath));
        bool bMissing = false;
        SModJson *pExisting = LoadProfileDocWithBackup(szPath, &bMissing);
        ModJsonFree(pExisting);
        if (bTaken || !bMissing)
            continue;
        SModJson *pDoc = NewEmptyProfileDoc();
        if (!pDoc) {
            *ppszWhy = "Out of memory.";
            return false;
        }
        WriteProfileHeaderFields(pDoc, P, false);
        const bool bOk = WriteJsonAtomic(szPath, pDoc, false);
        ModJsonFree(pDoc);
        if (!bOk) {
            *ppszWhy = "Unable to write the profile.";
            return false;
        }
        if (pszName && lNameSize)
            SDL_strlcpy(pszName, P.sProfileName, lNameSize);
        SDL_Log("save: imported profile \"%s\" to %s", P.sProfileName, szPath);
        return true;
    }
    *ppszWhy = "Too many profiles have that name.";
    return false;
}
