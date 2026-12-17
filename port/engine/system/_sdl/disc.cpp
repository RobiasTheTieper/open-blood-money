#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/xbox360.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/userfiles.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>

enum {
    DISC_MAX_NAME = 256,
    DISC_MAX_PATH = 1024,
    DISC_MAX_HOST_FILES = 2048,
    DISC_FIRST_HOST_SECTOR = 0x100
};

struct SDiscHostFile {
    char szPath[DISC_MAX_PATH];
    uint32 lSector;
    uint32 lSize;
    uint64 lBase;
    // An in-memory file (DiscAddMemoryFile): szPath is its virtual name.
    uint8 *pMemory;
};

struct SDisc {
    bool bDirectory;
    char szDirectory[DISC_MAX_PATH];
    SDiscHostFile *pHostFiles;
    uint32 lNumHostFiles;
    uint32 lNextHostSector;
    SDL_IOStream *pHostStream;
    uint32 lHostStreamIndex;
    bool bPcInstall;
    bool bPcZip;
    SDiscHostFile *pXboxAudio;
    uint32 aXboxAudioSectors[10];
};

struct SDirectoryMatch {
    const char *pszWanted;
    char szFound[DISC_MAX_NAME];
    bool bFound;
};

static SDisc s_Disc;

static uint32 SectorCount(uint32 lSize)
{
    return lSize / DISC_SECTOR_SIZE + (lSize % DISC_SECTOR_SIZE != 0);
}

static bool IsSeparator(char c)
{
    return c == '\\' || c == '/';
}

const char *DiscRootName(const char *pszName)
{
    const char *pszColon = strchr(pszName, ':');
    if (pszColon)
        pszName = pszColon + 1;
    while (IsSeparator(*pszName))
        pszName++;
    return pszName;
}

bool DiscModRawPath(const char *pszName, char *pszOut, size_t lOutSize)
{
    if (!pszName)
        return false;
    const char *pszRoot = DiscRootName(pszName);
    if (!*pszRoot)
        return false;
    const int lWritten = SDL_snprintf(pszOut, lOutSize, "raw/%s", pszRoot);
    if (lWritten <= 0 || static_cast<size_t>(lWritten) >= lOutSize)
        return false;
    for (char *p = pszOut; *p; p++) {
        if (*p == '\\') {
            *p = '/';
        } else if (*p == ';') {
            *p = 0;
            break;
        }
    }
    return true;
}

static bool NextComponent(const char **ppszName, char *pszComponent)
{
    const char *p = *ppszName;
    while (IsSeparator(*p))
        p++;
    uint32 lLength = 0;
    while (*p && !IsSeparator(*p) && *p != ';') {
        if (lLength + 1 < DISC_MAX_NAME)
            pszComponent[lLength++] = *p;
        p++;
    }
    while (*p && !IsSeparator(*p))
        p++;
    pszComponent[lLength] = 0;
    *ppszName = p;
    return lLength != 0;
}

static bool IsLastComponent(const char *pszName)
{
    while (IsSeparator(*pszName))
        pszName++;
    return *pszName == 0;
}

static SDL_EnumerationResult MatchDirectoryEntry(void *pUserData, const char *, const char *pszName)
{
    SDirectoryMatch *pMatch = static_cast<SDirectoryMatch *>(pUserData);
    if (SDL_strcasecmp(pszName, pMatch->pszWanted) != 0)
        return SDL_ENUM_CONTINUE;
    SDL_strlcpy(pMatch->szFound, pszName, sizeof(pMatch->szFound));
    pMatch->bFound = true;
    return SDL_ENUM_SUCCESS;
}

static bool HostResolvePath(const char *pszName, char *pszPath)
{
    char szComponent[DISC_MAX_NAME];
    const char *p = DiscRootName(pszName);
    SDL_strlcpy(pszPath, s_Disc.szDirectory, DISC_MAX_PATH);
    while (NextComponent(&p, szComponent)) {
        if (s_Disc.bPcZip) {
            char szChild[DISC_MAX_PATH];
            if (!PcInstallFind(pszPath, szComponent, szChild, sizeof(szChild)))
                return false;
            SDL_strlcpy(pszPath, szChild, DISC_MAX_PATH);
            continue;
        }
        SDirectoryMatch Match;
        Match.pszWanted = szComponent;
        Match.bFound = false;
        SDL_EnumerateDirectory(pszPath, MatchDirectoryEntry, &Match);
        if (!Match.bFound)
            return false;
        SDL_strlcat(pszPath, "/", DISC_MAX_PATH);
        SDL_strlcat(pszPath, Match.szFound, DISC_MAX_PATH);
        if (!IsLastComponent(p)) {
            SDL_PathInfo Info;
            if (!SDL_GetPathInfo(pszPath, &Info) || Info.type != SDL_PATHTYPE_DIRECTORY)
                return false;
        }
    }
    return true;
}

static SDiscHostFile *HostRegister(const char *pszPath, uint32 lSize)
{
    for (uint32 i = 0; i < s_Disc.lNumHostFiles; i++) {
        if (strcmp(s_Disc.pHostFiles[i].szPath, pszPath) == 0)
            return &s_Disc.pHostFiles[i];
    }
    if (s_Disc.lNumHostFiles == DISC_MAX_HOST_FILES)
        return 0;
    SDiscHostFile *pHostFile = &s_Disc.pHostFiles[s_Disc.lNumHostFiles++];
    SDL_strlcpy(pHostFile->szPath, pszPath, sizeof(pHostFile->szPath));
    pHostFile->lSector = s_Disc.lNextHostSector;
    pHostFile->lSize = lSize;
    s_Disc.lNextHostSector += SectorCount(lSize) + 1;
    return pHostFile;
}

static SDiscHostFile *HostFindMemoryFile(const char *pszName)
{
    const char *pszWanted = DiscRootName(pszName);
    for (uint32 i = 0; i < s_Disc.lNumHostFiles; i++) {
        SDiscHostFile *pHostFile = &s_Disc.pHostFiles[i];
        if (!pHostFile->pMemory)
            continue;
        const char *a = pHostFile->szPath;
        const char *b = pszWanted;
        while (*a && *b && *b != ';' && (SDL_tolower(*a) == SDL_tolower(*b) || (IsSeparator(*a) && IsSeparator(*b)))) {
            a++;
            b++;
        }
        if (*a == 0 && (*b == 0 || *b == ';'))
            return pHostFile;
    }
    return 0;
}

bool DiscAddMemoryFile(const char *pszName, const void *pData, uint32 lSize)
{
    if (!s_Disc.bDirectory || !pszName || HostFindMemoryFile(pszName) || s_Disc.lNumHostFiles == DISC_MAX_HOST_FILES)
        return false;
    uint8 *pCopy = static_cast<uint8 *>(SDL_malloc(lSize ? lSize : 1));
    if (!pCopy)
        return false;
    memcpy(pCopy, pData, lSize);
    SDiscHostFile *pHostFile = &s_Disc.pHostFiles[s_Disc.lNumHostFiles++];
    SDL_strlcpy(pHostFile->szPath, DiscRootName(pszName), sizeof(pHostFile->szPath));
    pHostFile->lSector = s_Disc.lNextHostSector;
    pHostFile->lSize = lSize;
    pHostFile->pMemory = pCopy;
    s_Disc.lNextHostSector += SectorCount(lSize) + 1;
    return true;
}

static bool HostFind(const char *pszName, SDiscFile *pFile)
{
    SDiscHostFile *pMemoryFile = HostFindMemoryFile(pszName);
    if (pMemoryFile) {
        pFile->lSector = pMemoryFile->lSector;
        pFile->lSize = pMemoryFile->lSize;
        return true;
    }
    char szPath[DISC_MAX_PATH];
    if (!HostResolvePath(pszName, szPath))
        return false;
    if (s_Disc.pXboxAudio && SDL_strcasecmp(PortBaseName(szPath), "XBox2_Eng.str") == 0) {
        pFile->lSector = s_Disc.pXboxAudio->lSector;
        pFile->lSize = s_Disc.pXboxAudio->lSize;
        return true;
    }
    uint64 base = 0;
    uint32 size;
    if (DiscIsXbox360()) {
        if (!Xbox360File(szPath, &base, &size))
            return false;
    } else {
        SDL_PathInfo Info;
        if (!SDL_GetPathInfo(szPath, &Info) || Info.type != SDL_PATHTYPE_FILE || Info.size > UINT32_MAX)
            return false;
        size = static_cast<uint32>(Info.size);
    }
    SDiscHostFile *pHostFile = HostRegister(szPath, size);
    if (!pHostFile)
        return false;
    pHostFile->lBase = base;
    pFile->lSector = pHostFile->lSector;
    pFile->lSize = pHostFile->lSize;
    return true;
}

static SDL_IOStream *HostStream(uint32 lIndex)
{
    if (s_Disc.pHostStream && (DiscIsXbox360() || s_Disc.lHostStreamIndex == lIndex))
        return s_Disc.pHostStream;
    if (s_Disc.pHostStream)
        SDL_CloseIO(s_Disc.pHostStream);
    s_Disc.pHostStream = SDL_IOFromFile(DiscIsXbox360() ? s_Disc.szDirectory : s_Disc.pHostFiles[lIndex].szPath, "rb");
    s_Disc.lHostStreamIndex = lIndex;
    return s_Disc.pHostStream;
}

static bool ReadAt(SDL_IOStream *pStream, int64 lOffset, void *pBuffer, uint32 lSize)
{
    if (SDL_SeekIO(pStream, lOffset, SDL_IO_SEEK_SET) < 0)
        return false;
    size_t lRead = SDL_ReadIO(pStream, pBuffer, lSize);
    memset(static_cast<char *>(pBuffer) + lRead, 0, lSize - lRead);
    return true;
}

size_t DiscReadXboxAudio(SDL_IOStream *pStream, uint64 offset, void *pBuffer, uint32 size)
{
    if (!pStream || !pBuffer || !s_Disc.pXboxAudio)
        return 0;
    const uint32 segmentSize = 256000000;
    uint8 *out = static_cast<uint8 *>(pBuffer);
    const uint64 length = s_Disc.pXboxAudio->lSize;
    while (size && offset < length) {
        const uint32 segment = static_cast<uint32>(offset / segmentSize);
        const uint32 within = static_cast<uint32>(offset % segmentSize);
        const uint32 count = SDL_min(size, SDL_min(segmentSize - within, static_cast<uint32>(length - offset)));
        const int64 start = static_cast<int64>(s_Disc.aXboxAudioSectors[segment]) * DISC_SECTOR_SIZE;
        if (SDL_SeekIO(pStream, start + within, SDL_IO_SEEK_SET) < 0 || SDL_ReadIO(pStream, out, count) != count)
            return 0;
        out += count;
        offset += count;
        size -= count;
    }
    return out - static_cast<uint8 *>(pBuffer);
}

static bool HostReadSectors(uint32 lSector, uint32 lNumSectors, void *pBuffer)
{
    for (uint32 i = 0; i < s_Disc.lNumHostFiles; i++) {
        SDiscHostFile *pHostFile = &s_Disc.pHostFiles[i];
        uint32 lEnd = pHostFile->lSector + SectorCount(pHostFile->lSize) + 1;
        if (lSector < pHostFile->lSector || lSector >= lEnd)
            continue;
        if (DiscIsXbox360() && !pHostFile->pMemory && PortEndsWithNoCase(pHostFile->szPath, ".whd")) {
            if (pHostFile->lSize > 16 * 1024 * 1024)
                return false;
            SDL_IOStream *stream = HostStream(i);
            uint8 *headers = static_cast<uint8 *>(SDL_malloc(pHostFile->lSize));
            if (!stream || !headers || SDL_SeekIO(stream, pHostFile->lBase, SDL_IO_SEEK_SET) < 0 ||
                SDL_ReadIO(stream, headers, pHostFile->lSize) != pHostFile->lSize) {
                SDL_free(headers);
                return false;
            }
            Xbox360WaveHeaders(headers, pHostFile->lSize);
            pHostFile->pMemory = headers;
        }
        if (pHostFile->pMemory) {
            const uint32 lOffset = (lSector - pHostFile->lSector) * DISC_SECTOR_SIZE;
            const uint32 lWant = lNumSectors * DISC_SECTOR_SIZE;
            const uint32 lAvail = lOffset < pHostFile->lSize ? pHostFile->lSize - lOffset : 0;
            const uint32 lCopy = lWant < lAvail ? lWant : lAvail;
            if (lCopy)
                memcpy(pBuffer, pHostFile->pMemory + lOffset, lCopy);
            memset(static_cast<char *>(pBuffer) + lCopy, 0, lWant - lCopy);
            return true;
        }
        SDL_IOStream *pStream = HostStream(i);
        if (!pStream)
            return false;
        int64 lOffset = static_cast<int64>(lSector - pHostFile->lSector) * DISC_SECTOR_SIZE;
        uint32 want = lNumSectors * DISC_SECTOR_SIZE;
        if (!DiscIsXbox360())
            return ReadAt(pStream, lOffset, pBuffer, want);
        uint32 bytes = lOffset < pHostFile->lSize ? SDL_min(want, pHostFile->lSize - uint32(lOffset)) : 0;
        uint8 *data = static_cast<uint8 *>(pBuffer);
        if (pHostFile == s_Disc.pXboxAudio) {
            if (DiscReadXboxAudio(pStream, lOffset, data, bytes) != bytes)
                return false;
            Xbox360SwapSamples(data, bytes);
        } else {
            if (SDL_SeekIO(pStream, pHostFile->lBase + lOffset, SDL_IO_SEEK_SET) < 0 ||
                SDL_ReadIO(pStream, data, bytes) != bytes)
                return false;
            if (PortEndsWithNoCase(pHostFile->szPath, ".wav")) {
                uint32 skip = lOffset ? 0 : 16;
                if (bytes > skip)
                    Xbox360SwapSamples(data + skip, bytes - skip);
            }
        }
        memset(data + bytes, 0, want - bytes);
        return true;
    }
    return false;
}

static bool OpenXboxAudio()
{
    uint32 total = 0;
    for (unsigned i = 0; i < SDL_arraysize(s_Disc.aXboxAudioSectors); ++i) {
        char name[32] = "XBox2_Eng.str";
        if (i)
            SDL_snprintf(name, sizeof(name), "XBox2_Eng.s%02u", i);
        char path[DISC_MAX_PATH];
        uint64 offset;
        uint32 size;
        if (!HostResolvePath(name, path) || !Xbox360File(path, &offset, &size))
            return false;
        s_Disc.aXboxAudioSectors[i] = offset / DISC_SECTOR_SIZE;
        total += size;
    }
    s_Disc.pXboxAudio = HostRegister(s_Disc.szDirectory, total);
    return s_Disc.pXboxAudio != nullptr;
}

static bool HostOpen(const char *pszPath, bool bPcZip = false)
{
    s_Disc.bDirectory = true;
    s_Disc.bPcZip = bPcZip;
    SDL_strlcpy(s_Disc.szDirectory, pszPath, sizeof(s_Disc.szDirectory));
    s_Disc.pHostFiles = static_cast<SDiscHostFile *>(SDL_calloc(DISC_MAX_HOST_FILES, sizeof(SDiscHostFile)));
    s_Disc.lNumHostFiles = 0;
    s_Disc.lNextHostSector = DISC_FIRST_HOST_SECTOR;
    if (!s_Disc.pHostFiles) {
        DiscClose();
        return false;
    }
    SDiscFile File;
    s_Disc.bPcInstall = bPcZip && Xbox360Source(pszPath) ? OpenXboxAudio() : bPcZip || (HostFind("Scenes/HitmanBloodMoney.ZIP", &File) && !HostFind("HITMAN3.ELF", &File));
    if (!s_Disc.bPcInstall) {
        DiscClose();
        return false;
    }
    return true;
}

bool DiscOpen(const char *pszPath)
{
    DiscClose();
    char szResolved[USER_FILE_MAX_PATH];
    if (!UserResolveContainerPath(pszPath, szResolved))
        return false;
    SDL_PathInfo Info;
    if (SDL_GetPathInfo(szResolved, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY)
        return HostOpen(szResolved);
    if (PcZipSource(szResolved)) {
        const char *pszRoot = PcZipRoot(szResolved);
        if (pszRoot[0])
            return HostOpen(pszRoot, true);
    }
    return false;
}

void DiscClose()
{
    if (s_Disc.pHostStream)
        SDL_CloseIO(s_Disc.pHostStream);
    for (uint32 i = 0; s_Disc.pHostFiles && i < s_Disc.lNumHostFiles; i++)
        SDL_free(s_Disc.pHostFiles[i].pMemory);
    SDL_free(s_Disc.pHostFiles);
    memset(&s_Disc, 0, sizeof(s_Disc));
}

bool DiscIsPcInstall()
{
    return s_Disc.bPcInstall;
}

const char *DiscDirectory()
{
    return s_Disc.bDirectory ? s_Disc.szDirectory : "";
}

bool DiscFind(const char *pszName, SDiscFile *pFile)
{
    if (s_Disc.bDirectory)
        return HostFind(pszName, pFile);
    return false;
}

bool DiscReadSectors(uint32 lSector, uint32 lNumSectors, void *pBuffer)
{
    if (s_Disc.bDirectory)
        return HostReadSectors(lSector, lNumSectors, pBuffer);
    return false;
}

struct SHostDirectoryList {
    DiscDirectoryCallback pCallback;
    void *pUserData;
    char szDirectory[DISC_MAX_PATH];
};

static SDL_EnumerationResult HostListDirectoryEntry(void *pUserData, const char *, const char *pszName)
{
    SHostDirectoryList *pList = static_cast<SHostDirectoryList *>(pUserData);
    char szPath[DISC_MAX_PATH];
    SDL_snprintf(szPath, sizeof(szPath), "%s/%s", pList->szDirectory, pszName);
    SDL_PathInfo Info;
    bool bDirectory = SDL_GetPathInfo(szPath, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY;
    pList->pCallback(pList->pUserData, pszName, bDirectory);
    return SDL_ENUM_CONTINUE;
}

bool DiscListDirectory(const char *pszPath, DiscDirectoryCallback pCallback, void *pUserData)
{
    if (!pCallback)
        return false;
    if (s_Disc.bDirectory) {
        SHostDirectoryList List;
        List.pCallback = pCallback;
        List.pUserData = pUserData;
        if (!HostResolvePath(pszPath, List.szDirectory))
            return false;
        if (s_Disc.bPcZip)
            return PcZipList(List.szDirectory, pCallback, pUserData);
        SDL_EnumerateDirectory(List.szDirectory, HostListDirectoryEntry, &List);
        return true;
    }
    return false;
}

bool DiscIsXbox360()
{
    return s_Disc.pXboxAudio != nullptr;
}

SZipArchive *DiscOpenArchive(const char *pszArchive)
{
    char szPath[DISC_MAX_PATH];
    if (!pszArchive || !s_Disc.bDirectory || HostFindMemoryFile(pszArchive) || !HostResolvePath(pszArchive, szPath))
        return nullptr;
    return ZipArchiveOpen(szPath);
}

bool DiscArchiveSceneName(const char *pszArchive, char *pszName, uint32 lNameSize)
{
    if (!pszName || lNameSize < 2)
        return false;
    SZipArchive *pZip = DiscOpenArchive(pszArchive);
    bool bFound = false;
    const uint32 lCount = ZipArchiveCount(pZip);
    for (uint32 i = 0; i < lCount && !bFound; i++) {
        const char *pszBase = PortBaseName(ZipArchiveName(pZip, i));
        const size_t lBaseLength = SDL_strlen(pszBase);
        if (lBaseLength > 4 && PortEndsWithNoCase(pszBase, ".SUP")) {
            size_t lStem = lBaseLength - 4;
            if (lStem >= lNameSize)
                lStem = lNameSize - 1;
            memcpy(pszName, pszBase, lStem);
            pszName[lStem] = 0;
            bFound = true;
        }
    }
    ZipArchiveClose(pZip);
    return bFound;
}
