#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pczip.h"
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
};

struct SDirectoryMatch {
    const char *pszWanted;
    char szFound[DISC_MAX_NAME];
    bool bFound;
};

static SDisc s_Disc;

static uint32 ReadLittle32(const uint8 *pData)
{
    return pData[0] | (pData[1] << 8) | (pData[2] << 16) | (static_cast<uint32>(pData[3]) << 24);
}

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
    SDL_PathInfo Info;
    if (!SDL_GetPathInfo(szPath, &Info) || Info.type != SDL_PATHTYPE_FILE || Info.size > UINT32_MAX)
        return false;
    SDiscHostFile *pHostFile = HostRegister(szPath, static_cast<uint32>(Info.size));
    if (!pHostFile)
        return false;
    pFile->lSector = pHostFile->lSector;
    pFile->lSize = pHostFile->lSize;
    return true;
}

static SDL_IOStream *HostStream(uint32 lIndex)
{
    if (s_Disc.pHostStream && s_Disc.lHostStreamIndex == lIndex)
        return s_Disc.pHostStream;
    if (s_Disc.pHostStream)
        SDL_CloseIO(s_Disc.pHostStream);
    s_Disc.pHostStream = SDL_IOFromFile(s_Disc.pHostFiles[lIndex].szPath, "rb");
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

static bool HostReadSectors(uint32 lSector, uint32 lNumSectors, void *pBuffer)
{
    for (uint32 i = 0; i < s_Disc.lNumHostFiles; i++) {
        SDiscHostFile *pHostFile = &s_Disc.pHostFiles[i];
        uint32 lEnd = pHostFile->lSector + SectorCount(pHostFile->lSize) + 1;
        if (lSector < pHostFile->lSector || lSector >= lEnd)
            continue;
        if (pHostFile->pMemory) {
            const uint32 lOffset = (lSector - pHostFile->lSector) * DISC_SECTOR_SIZE;
            const uint32 lWant = lNumSectors * DISC_SECTOR_SIZE;
            const uint32 lAvail = lOffset < pHostFile->lSize ? pHostFile->lSize - lOffset : 0;
            const uint32 lCopy = lWant < lAvail ? lWant : lAvail;
            memcpy(pBuffer, pHostFile->pMemory + lOffset, lCopy);
            memset(static_cast<char *>(pBuffer) + lCopy, 0, lWant - lCopy);
            return true;
        }
        SDL_IOStream *pStream = HostStream(i);
        if (!pStream)
            return false;
        int64 lOffset = static_cast<int64>(lSector - pHostFile->lSector) * DISC_SECTOR_SIZE;
        return ReadAt(pStream, lOffset, pBuffer, lNumSectors * DISC_SECTOR_SIZE);
    }
    return false;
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
    // Only accept a valid Blood Money PC installation (folder or ZIP).
    SDiscFile File;
    s_Disc.bPcInstall = bPcZip || (HostFind("Scenes/HitmanBloodMoney.ZIP", &File) && !HostFind("HITMAN3.ELF", &File));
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

bool DiscIsOpen()
{
    return s_Disc.bDirectory;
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

static uint32 ReadLittle16(const uint8 *pData)
{
    return pData[0] | (pData[1] << 8);
}

// Reads a byte range of a disc file through sector reads.
static bool DiscReadFileRange(const SDiscFile *pFile, uint32 lOffset, void *pBuffer, uint32 lSize)
{
    if (lOffset >= pFile->lSize)
        return false;
    if (lSize > pFile->lSize - lOffset)
        lSize = pFile->lSize - lOffset;
    uint32 lStartSector = lOffset / DISC_SECTOR_SIZE;
    uint32 lEndSector = (lOffset + lSize + DISC_SECTOR_SIZE - 1) / DISC_SECTOR_SIZE;
    uint32 lSectors = lEndSector - lStartSector;
    uint8 *pData = static_cast<uint8 *>(SDL_malloc(lSectors * DISC_SECTOR_SIZE));
    if (!pData)
        return false;
    bool bRead = DiscReadSectors(pFile->lSector + lStartSector, lSectors, pData);
    if (bRead)
        memcpy(pBuffer, pData + (lOffset - lStartSector * DISC_SECTOR_SIZE), lSize);
    SDL_free(pData);
    return bRead;
}

bool DiscArchiveSceneName(const char *pszArchive, char *pszName, uint32 lNameSize)
{
    enum {
        ZIP_END_SIGNATURE = 0x06054b50,
        ZIP_CENTRAL_SIGNATURE = 0x02014b50,
        ZIP_END_SIZE = 22,
        ZIP_CENTRAL_HEADER_SIZE = 46,
        ZIP_MAX_COMMENT = 65535
    };
    SDiscFile File;
    if (!pszArchive || !pszName || lNameSize < 2 || !DiscFind(pszArchive, &File))
        return false;
    if (File.lSize < ZIP_END_SIZE)
        return false;
    uint32 lTailSize = File.lSize < ZIP_END_SIZE + ZIP_MAX_COMMENT ? File.lSize : ZIP_END_SIZE + ZIP_MAX_COMMENT;
    uint8 *pTail = static_cast<uint8 *>(SDL_malloc(lTailSize));
    if (!pTail)
        return false;
    bool bFound = false;
    if (DiscReadFileRange(&File, File.lSize - lTailSize, pTail, lTailSize)) {
        int32 lEnd = -1;
        for (int32 i = static_cast<int32>(lTailSize) - ZIP_END_SIZE; i >= 0; i--) {
            if (ReadLittle32(pTail + i) == ZIP_END_SIGNATURE) {
                lEnd = i;
                break;
            }
        }
        if (lEnd >= 0) {
            uint32 lEntries = ReadLittle16(pTail + lEnd + 10);
            uint32 lCentralSize = ReadLittle32(pTail + lEnd + 12);
            uint32 lCentralOffset = ReadLittle32(pTail + lEnd + 16);
            // ZIP64 archives store these fields as 0xffff/0xffffffff markers;
            // the game's scene archives are plain ZIP, so skip them.
            if (lEntries && lEntries != 0xffff && lCentralSize && lCentralSize != 0xffffffff && lCentralOffset != 0xffffffff &&
                lCentralOffset <= File.lSize && lCentralSize <= File.lSize - lCentralOffset) {
                uint8 *pCentral = static_cast<uint8 *>(SDL_malloc(lCentralSize));
                if (pCentral) {
                    if (DiscReadFileRange(&File, lCentralOffset, pCentral, lCentralSize)) {
                        uint32 lOffset = 0;
                        for (uint32 i = 0; i < lEntries && lOffset + ZIP_CENTRAL_HEADER_SIZE <= lCentralSize; i++) {
                            const uint8 *pRecord = pCentral + lOffset;
                            if (ReadLittle32(pRecord) != ZIP_CENTRAL_SIGNATURE)
                                break;
                            uint32 lRecordName = ReadLittle16(pRecord + 28);
                            uint32 lExtra = ReadLittle16(pRecord + 30);
                            uint32 lComment = ReadLittle16(pRecord + 32);
                            if (lOffset + ZIP_CENTRAL_HEADER_SIZE + lRecordName > lCentralSize)
                                break;
                            const char *pszEntry = reinterpret_cast<const char *>(pRecord + ZIP_CENTRAL_HEADER_SIZE);
                            uint32 lBase = 0;
                            for (uint32 j = 0; j < lRecordName; j++) {
                                if (pszEntry[j] == '/' || pszEntry[j] == '\\')
                                    lBase = j + 1;
                            }
                            uint32 lBaseLength = lRecordName - lBase;
                            if (lBaseLength > 4 && SDL_strncasecmp(pszEntry + lBase + lBaseLength - 4, ".SUP", 4) == 0) {
                                uint32 lStem = lBaseLength - 4;
                                if (lStem >= lNameSize)
                                    lStem = lNameSize - 1;
                                memcpy(pszName, pszEntry + lBase, lStem);
                                pszName[lStem] = 0;
                                bFound = lStem != 0;
                                break;
                            }
                            lOffset += ZIP_CENTRAL_HEADER_SIZE + lRecordName + lExtra + lComment;
                        }
                    }
                    SDL_free(pCentral);
                }
            }
        }
    }
    SDL_free(pTail);
    return bFound;
}
