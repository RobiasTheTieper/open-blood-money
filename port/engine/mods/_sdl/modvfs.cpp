#include "engine/mods/_sdl/modinternal.h"

using namespace ModInternal;

static void LockVfs()
{
    if (s_Mods.pVfsLock)
        SDL_LockMutex(s_Mods.pVfsLock);
}

static void UnlockVfs()
{
    if (s_Mods.pVfsLock)
        SDL_UnlockMutex(s_Mods.pVfsLock);
}

// Drops what the VFS remembers about the active set: the unpacked file and
// the prefix answers.
void ModInternal::InvalidateVfsCache()
{
    LockVfs();
    SDL_free(s_Mods.Cache.pData);
    SDL_zero(s_Mods.Cache);
    s_Mods.lPrefixCount = 0;
    UnlockVfs();
}

// The active mod that serves pszRelativePath: the last in activation order
// that has it, so a mod overrides the mods it depends on.
static const SModInfo *VfsOwner(const char *pszRelativePath, size_t *plSize)
{
    if (s_Mods.bSafeMode || !pszRelativePath || !pszRelativePath[0])
        return 0;
    for (int32 i = s_Mods.lActiveOrderCount - 1; i >= 0; i--) {
        const SModInfo &Mod = s_Mods.aMods[s_Mods.alActiveOrder[i]];
        if (ModPackageFileSize(Mod.pPackage, pszRelativePath, plSize))
            return &Mod;
    }
    return 0;
}

SDL_IOStream *ModVfsStream(const char *path)
{
    size_t size = 0;
    auto owner = VfsOwner(path, &size);
    return owner ? ModPackageOpenStream(owner->pPackage, path) : nullptr;
}

bool ModVfsExists(const char *pszRelativePath)
{
    size_t lSize = 0;
    return VfsOwner(pszRelativePath, &lSize) != 0;
}

bool ModVfsSize(const char *pszRelativePath, size_t *plSize)
{
    size_t lSize = 0;
    if (!VfsOwner(pszRelativePath, &lSize))
        return false;
    if (plSize)
        *plSize = lSize;
    return true;
}

void *ModVfsReadFile(const char *pszRelativePath, size_t *plSize)
{
    if (s_Mods.bSafeMode || !pszRelativePath || !pszRelativePath[0])
        return 0;
    for (int32 i = s_Mods.lActiveOrderCount - 1; i >= 0; i--) {
        void *pData = ModPackageReadFile(s_Mods.aMods[s_Mods.alActiveOrder[i]].pPackage, pszRelativePath, plSize);
        if (pData)
            return pData;
    }
    return 0;
}

int64 ModVfsReadRange(const char *pszRelativePath, uint64 lOffset, void *pDst, size_t lSize)
{
    if (s_Mods.bSafeMode || !pszRelativePath || !pszRelativePath[0])
        return -1;
    LockVfs();
    SModVfsCache &Cache = s_Mods.Cache;
    if (!Cache.pData || SDL_strcmp(Cache.szPath, pszRelativePath) != 0) {
        SDL_free(Cache.pData);
        SDL_zero(Cache);
        size_t lFileSize = 0;
        void *pData = ModVfsReadFile(pszRelativePath, &lFileSize);
        if (!pData) {
            UnlockVfs();
            return -1;
        }
        Cache.pData = pData;
        Cache.lSize = lFileSize;
        SDL_strlcpy(Cache.szPath, pszRelativePath, sizeof(Cache.szPath));
    }
    size_t lCopy = 0;
    if (lOffset < Cache.lSize) {
        const size_t lAvail = Cache.lSize - static_cast<size_t>(lOffset);
        lCopy = lSize < lAvail ? lSize : lAvail;
        if (lCopy && pDst)
            SDL_memcpy(pDst, static_cast<const uint8 *>(Cache.pData) + lOffset, lCopy);
    }
    UnlockVfs();
    return static_cast<int64>(lCopy);
}

bool ModVfsHasPrefix(const char *pszPrefix)
{
    if (s_Mods.bSafeMode || !pszPrefix || !pszPrefix[0] || s_Mods.lActiveOrderCount == 0)
        return false;
    LockVfs();
    for (int32 i = 0; i < s_Mods.lPrefixCount; i++) {
        if (SDL_strcmp(s_Mods.aPrefixes[i].szPrefix, pszPrefix) == 0) {
            const bool bHas = s_Mods.aPrefixes[i].bHas;
            UnlockVfs();
            return bHas;
        }
    }
    bool bHas = false;
    for (int32 i = 0; i < s_Mods.lActiveOrderCount && !bHas; i++)
        bHas = ModPackageHasPrefix(s_Mods.aMods[s_Mods.alActiveOrder[i]].pPackage, pszPrefix);
    if (s_Mods.lPrefixCount < MOD_VFS_PREFIX_CACHE && SDL_strlen(pszPrefix) < sizeof(s_Mods.aPrefixes[0].szPrefix)) {
        SModVfsPrefix &Entry = s_Mods.aPrefixes[s_Mods.lPrefixCount++];
        SDL_strlcpy(Entry.szPrefix, pszPrefix, sizeof(Entry.szPrefix));
        Entry.bHas = bHas;
    }
    UnlockVfs();
    return bHas;
}
