#include "hitman3/gui/_sdl/saveinternal.h"
#if defined(__APPLE__)
#include "mobile/filepicker.h"
#include "engine/system/_sdl/settingssdl.h"
#endif
#include "hitman3/levelcontrol/levellinking.h"

namespace SaveStorage {

// Whether the profile header last read from a file had its own options: an
// imported profile has none, and keeps the settings in effect instead.
bool s_bLoadedHeaderHasOptions = true;

bool ProfileBackupPath(const char *pszPath, char *pszOut, size_t lOutSize)
{
    const int lLen = SDL_snprintf(pszOut, lOutSize, "%s.bak", pszPath);
    return lLen > 0 && static_cast<size_t>(lLen) < lOutSize;
}

// Gives a profile document empty "saves" slots and "quicksave" where it has none.
void AddMissingSaveEntries(SModJson *pRoot)
{
    if (!ModJsonGet(pRoot, "saves")) {
        SModJson *pSaves = ModJsonNewArray();
        for (int32 i = 0; i < OBM_SAVE_SLOTS; i++)
            SavePush(pSaves, ModJsonNewNull());
        SaveSet(pRoot, "saves", pSaves);
    }
    if (!ModJsonGet(pRoot, "quicksave"))
        SaveSet(pRoot, "quicksave", ModJsonNewNull());
}

SModJson *NewEmptyProfileDoc()
{
    SModJson *pRoot = ModJsonNewObject();
    if (!pRoot)
        return 0;
    AddMissingSaveEntries(pRoot);
    return pRoot;
}

static SModJson *LoadProfileDocFromFile(const char *pszPath, bool *missing, bool forUpdate, bool *unavailable)
{
    SModJson *pRoot;
#if defined(SDL_PLATFORM_IOS)
    if (IosSharedPath(pszPath)) {
        size_t size = 0;
        char *bytes = IosReadProfile(pszPath, OBM_PROFILE_MAX_FILE_SIZE, &size, missing, forUpdate);
        pRoot = bytes ? ModJsonParse(bytes, size) : 0;
        SDL_free(bytes);
    } else
#endif
    {
        if (missing)
            *missing = !SDL_GetPathInfo(pszPath, 0);
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(pszPath, &info))
            return nullptr;
        if (info.type != SDL_PATHTYPE_FILE || info.size > OBM_PROFILE_MAX_FILE_SIZE) {
            *unavailable = true;
            return nullptr;
        }
        size_t size = 0;
        char *bytes = static_cast<char *>(SDL_LoadFile(pszPath, &size));
        if (!bytes || size != info.size) {
            SDL_free(bytes);
            *unavailable = true;
            return nullptr;
        }
        pRoot = ModJsonParse(bytes, size);
        SDL_free(bytes);
    }
    if (pRoot && pRoot->eType == MOD_JSON_OBJECT) {
        IdentifyLegacyCampaign(pRoot);
        return pRoot;
    }
    ModJsonFree(pRoot);
    return 0;
}

// All consumers select the same document. A parseable object without a
// profile name is damaged too. A newer schema must never be overwritten,
// even if its required fields have changed.
static SModJson *SelectDocument(const char *path, bool forUpdate, bool *missing, bool *recovered)
{
    bool absent = false;
    if (recovered)
        *recovered = false;
    if (missing)
        *missing = false;
    char backup[USER_FILE_MAX_PATH];
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (attempt && !ProfileBackupPath(path, backup, sizeof(backup)))
            return nullptr;
        bool fileMissing = false;
        const char *candidate = attempt ? backup : path;
        bool unavailable = false;
        SModJson *doc = LoadProfileDocFromFile(candidate, &fileMissing, forUpdate && !attempt, &unavailable);
        if (forUpdate && unavailable) {
            SDL_Log("save: refusing to replace unreadable profile %s", candidate);
            return nullptr;
        }
        int32 version = 0;
        if (forUpdate && doc && IsProfileSchemaTooNew(doc, &version)) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "save: refusing to overwrite %s (unsupported schema_version %d)", candidate, version);
            ModJsonFree(doc);
            return nullptr;
        }
        if (HasProfileHeader(doc)) {
            if (recovered)
                *recovered = attempt != 0;
            return doc;
        }
        ModJsonFree(doc);
        absent = attempt ? absent && fileMissing : fileMissing;
    }
    if (missing)
        *missing = absent;
    if (!forUpdate)
        return nullptr;
    if (absent)
        return NewEmptyProfileDoc();
#if defined(SDL_PLATFORM_IOS)
    if (IosSharedPath(path))
        return 0; // An unavailable provider or damaged shared profile must never be replaced.
#endif
    char szDamaged[USER_FILE_MAX_PATH];
    if (!UserRenameDamagedFile(path, szDamaged, sizeof(szDamaged))) {
        SDL_Log("save: %s is damaged and could not be moved aside: %s", path, SDL_GetError());
        return 0;
    }
    SDL_Log("save: %s is damaged; moved to %s and starting a new profile", path, szDamaged);
    return NewEmptyProfileDoc();
}

SModJson *LoadProfileDocWithBackup(const char *path, bool *missing)
{
    return SelectDocument(path, false, missing, nullptr);
}

SModJson *LoadProfileHeaderWithBackup(const char *path, sProfileHeader *header, bool *missing)
{
    SModJson *doc = LoadProfileDocWithBackup(path, missing);
    if (!doc)
        return nullptr;
    if (!ReadProfileHeaderFields(doc, *header)) {
        ModJsonFree(doc);
        return nullptr;
    }
    s_bLoadedHeaderHasOptions = ModJsonGet(doc, "options") != nullptr;
    return doc;
}

SModJson *LoadOrCreateProfileDoc(const char *path, const char *owner, bool *recovered)
{
    SModJson *doc = SelectDocument(path, true, nullptr, recovered);
    if (doc && HasProfileHeader(doc)) {
        const bool standalone = !owner || !*owner;
        if (standalone != QuickSaveOnly(doc) || (!standalone && !ProfileNamesCollide(owner, ModJsonString(doc, "profile_name", "")))) {
            SDL_Log("save: refusing to replace another profile at %s", path);
            ModJsonFree(doc);
            return nullptr;
        }
    }
    return doc;
}

bool WriteJsonAtomic(const char *pszPath, const SModJson *pRoot, bool bBackupExisting)
{
    char *pszJson = ModJsonSerialize(pRoot, true);
    if (!pszJson)
        return false;
    const size_t lLen = SDL_strlen(pszJson);
    // The reader refuses a larger file and would set it aside as damaged, so
    // keep the file as it is instead.
    if (lLen > static_cast<size_t>(OBM_PROFILE_MAX_FILE_SIZE)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "save: refusing to write %s: %llu bytes is over the %d-byte profile limit", pszPath,
            static_cast<unsigned long long>(lLen), OBM_PROFILE_MAX_FILE_SIZE);
        SDL_free(pszJson);
        return false;
    }
    const bool bOk =
#if defined(SDL_PLATFORM_IOS)
        IosSharedPath(pszPath) ? IosWriteProfile(pszPath, pszJson, lLen, bBackupExisting) :
#endif
        bBackupExisting ? UserWriteFileBackup(pszPath, pszJson, lLen)
                        : UserWriteFile(pszPath, pszJson, lLen);
    SDL_free(pszJson);
    if (!bOk)
        SDL_Log("save: cannot write %s: %s", pszPath, SDL_GetError());
    return bOk;
}

} // namespace SaveStorage
