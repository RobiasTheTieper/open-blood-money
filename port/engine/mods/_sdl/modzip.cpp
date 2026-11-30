#include "engine/mods/_sdl/modzip.h"
#include "engine/system/_sdl/userfiles.h"
#include <zlib.h>

enum {
    ZIP_EOCD_SIG = 0x06054b50u,
    ZIP_CD_SIG = 0x02014b50u,
    ZIP_LFH_SIG = 0x04034b50u,
    ZIP_METHOD_STORED = 0,
    ZIP_METHOD_DEFLATE = 8,
    ZIP_FLAG_ENCRYPTED = 0x0001,
    ZIP_EOCD_SIZE = 22,
    ZIP_CD_HEADER_SIZE = 46,
    ZIP_LFH_SIZE = 30,
    ZIP_EOCD_SEARCH_MAX = 65557,
    // Zip64 archives store this in the 16-bit and 32-bit fields and keep the
    // real values in an extra record, which this reader does not support.
    ZIP64_MARKER_16 = 0xffff
};

static const uint32 ZIP64_MARKER_32 = 0xffffffffu;

struct SZipEntry {
    char *pszName;
    uint16 lMethod;
    uint32 lCompressedSize;
    uint32 lUncompressedSize;
    uint32 lLocalHeaderOffset;
};

struct SModPackage {
    bool bArchive;
    char szPath[USER_FILE_MAX_PATH];
    // Optional single top-level folder prefix inside a zip (e.g. "my_mod/").
    char szPrefix[256];
    SZipEntry *pEntries;
    uint32 lEntryCount;
    Sint64 lArchiveSize;
};

static uint16 ReadU16(const uint8 *p)
{
    return static_cast<uint16>(p[0] | (static_cast<uint16>(p[1]) << 8));
}

static uint32 ReadU32(const uint8 *p)
{
    return static_cast<uint32>(p[0]) | (static_cast<uint32>(p[1]) << 8) |
        (static_cast<uint32>(p[2]) << 16) | (static_cast<uint32>(p[3]) << 24);
}

bool ModPackageNormalizePath(const char *pszIn, char *pszOut, size_t lOutSize)
{
    if (!pszIn || !pszOut || lOutSize == 0)
        return false;
    size_t lOut = 0;
    const char *p = pszIn;
    for (;;) {
        while (*p == '/' || *p == '\\')
            p++;
        if (!*p)
            break;
        const char *pszStart = p;
        while (*p && *p != '/' && *p != '\\') {
            const unsigned char c = static_cast<unsigned char>(*p);
            if (c < 0x20 || c == 0x7f || c == ':')
                return false;
            p++;
        }
        const size_t lLength = static_cast<size_t>(p - pszStart);
        // Windows drops trailing dots and spaces from a name, so ".. " and
        // "..." reach the parent as surely as "..". Refusing every component
        // that ends in either also refuses "." and "..".
        const char cLast = pszStart[lLength - 1];
        if (cLast == '.' || cLast == ' ')
            return false;
        const size_t lSeparator = lOut ? 1 : 0;
        if (lOut + lSeparator + lLength + 1 > lOutSize)
            return false;
        if (lSeparator)
            pszOut[lOut++] = '/';
        SDL_memcpy(pszOut + lOut, pszStart, lLength);
        lOut += lLength;
    }
    pszOut[lOut] = 0;
    return lOut > 0;
}

static const SZipEntry *FindZipEntry(const SModPackage *pPackage, const char *pszRelative)
{
    char szNorm[USER_FILE_MAX_PATH];
    if (!ModPackageNormalizePath(pszRelative, szNorm, sizeof(szNorm)))
        return 0;
    char szFull[USER_FILE_MAX_PATH];
    const int lWritten = SDL_snprintf(szFull, sizeof(szFull), "%s%s", pPackage->szPrefix, szNorm);
    if (lWritten <= 0 || static_cast<size_t>(lWritten) >= sizeof(szFull))
        return 0;
    for (uint32 i = 0; i < pPackage->lEntryCount; i++) {
        if (SDL_strcasecmp(pPackage->pEntries[i].pszName, szFull) == 0)
            return &pPackage->pEntries[i];
    }
    return 0;
}

// The checks an entry has to pass to be listed at all: what can be decided
// from the central directory alone.
static bool ZipEntrySizesValid(uint16 lFlags, uint16 lMethod, uint32 lCompSize, uint32 lUncompSize, uint32 lLocalOffset,
    Sint64 lArchiveSize)
{
    if (lFlags & ZIP_FLAG_ENCRYPTED)
        return false;
    if (lMethod != ZIP_METHOD_STORED && lMethod != ZIP_METHOD_DEFLATE)
        return false;
    if (lCompSize == ZIP64_MARKER_32 || lUncompSize == ZIP64_MARKER_32 || lLocalOffset == ZIP64_MARKER_32)
        return false;
    if (lUncompSize > static_cast<uint32>(MOD_PACKAGE_MAX_FILE_SIZE))
        return false;
    const uint64 lDataEnd = static_cast<uint64>(lLocalOffset) + ZIP_LFH_SIZE + lCompSize;
    if (lDataEnd > static_cast<uint64>(lArchiveSize))
        return false;
    if (lMethod == ZIP_METHOD_STORED)
        return lCompSize == lUncompSize;
    return static_cast<uint64>(lUncompSize) <= static_cast<uint64>(lCompSize) * MOD_ZIP_MAX_RATIO;
}

static bool ParseZipIndex(SModPackage *pPackage)
{
    SDL_IOStream *pIo = SDL_IOFromFile(pPackage->szPath, "rb");
    if (!pIo)
        return false;
    const Sint64 lFileSize = SDL_GetIOSize(pIo);
    if (lFileSize < ZIP_EOCD_SIZE) {
        SDL_CloseIO(pIo);
        return false;
    }
    pPackage->lArchiveSize = lFileSize;
    size_t lTailSize = static_cast<size_t>(lFileSize < ZIP_EOCD_SEARCH_MAX ? lFileSize : ZIP_EOCD_SEARCH_MAX);
    uint8 *pTail = static_cast<uint8 *>(SDL_malloc(lTailSize));
    if (!pTail) {
        SDL_CloseIO(pIo);
        return false;
    }
    if (SDL_SeekIO(pIo, lFileSize - static_cast<Sint64>(lTailSize), SDL_IO_SEEK_SET) < 0 ||
        SDL_ReadIO(pIo, pTail, lTailSize) != lTailSize) {
        SDL_free(pTail);
        SDL_CloseIO(pIo);
        return false;
    }
    Sint64 lEocd = -1;
    for (Sint64 i = static_cast<Sint64>(lTailSize) - ZIP_EOCD_SIZE; i >= 0; i--) {
        if (ReadU32(pTail + i) == ZIP_EOCD_SIG) {
            uint16 lCommentLen = ReadU16(pTail + i + 20);
            if (static_cast<size_t>(i + ZIP_EOCD_SIZE + lCommentLen) == lTailSize) {
                lEocd = i;
                break;
            }
        }
    }
    if (lEocd < 0) {
        SDL_free(pTail);
        SDL_CloseIO(pIo);
        return false;
    }
    const uint16 lTotalEntries = ReadU16(pTail + lEocd + 10);
    const uint32 lCdSize = ReadU32(pTail + lEocd + 12);
    const uint32 lCdOffset = ReadU32(pTail + lEocd + 16);
    SDL_free(pTail);
    if (lTotalEntries == ZIP64_MARKER_16 || lCdSize == ZIP64_MARKER_32 || lCdOffset == ZIP64_MARKER_32 ||
        static_cast<Sint64>(lCdOffset) + static_cast<Sint64>(lCdSize) > lFileSize) {
        SDL_CloseIO(pIo);
        return false;
    }
    uint8 *pCd = static_cast<uint8 *>(SDL_malloc(lCdSize ? lCdSize : 1));
    if (!pCd) {
        SDL_CloseIO(pIo);
        return false;
    }
    if (SDL_SeekIO(pIo, lCdOffset, SDL_IO_SEEK_SET) < 0 || SDL_ReadIO(pIo, pCd, lCdSize) != lCdSize) {
        SDL_free(pCd);
        SDL_CloseIO(pIo);
        return false;
    }
    SDL_CloseIO(pIo);
    pPackage->pEntries = static_cast<SZipEntry *>(SDL_calloc(lTotalEntries ? lTotalEntries : 1, sizeof(SZipEntry)));
    if (!pPackage->pEntries) {
        SDL_free(pCd);
        return false;
    }
    size_t lPos = 0;
    uint32 lCount = 0;
    uint32 lSkipped = 0;
    for (uint32 lSeen = 0; lPos + ZIP_CD_HEADER_SIZE <= lCdSize && lSeen < lTotalEntries; lSeen++) {
        if (ReadU32(pCd + lPos) != ZIP_CD_SIG)
            break;
        const uint16 lFlags = ReadU16(pCd + lPos + 8);
        const uint16 lMethod = ReadU16(pCd + lPos + 10);
        const uint32 lCompSize = ReadU32(pCd + lPos + 20);
        const uint32 lUncompSize = ReadU32(pCd + lPos + 24);
        const uint16 lNameLen = ReadU16(pCd + lPos + 28);
        const uint16 lExtraLen = ReadU16(pCd + lPos + 30);
        const uint16 lCommentLen = ReadU16(pCd + lPos + 32);
        const uint32 lLocalOffset = ReadU32(pCd + lPos + 42);
        const size_t lRecord = static_cast<size_t>(ZIP_CD_HEADER_SIZE) + lNameLen + lExtraLen + lCommentLen;
        if (lPos + lRecord > lCdSize)
            break;
        char szRawName[USER_FILE_MAX_PATH];
        char szName[USER_FILE_MAX_PATH];
        const char *pRawName = reinterpret_cast<const char *>(pCd + lPos + ZIP_CD_HEADER_SIZE);
        const bool bFits = lNameLen > 0 && lNameLen < sizeof(szRawName);
        if (bFits) {
            SDL_memcpy(szRawName, pRawName, lNameLen);
            szRawName[lNameLen] = 0;
        }
        lPos += lRecord;
        // Directory entries carry no data.
        if (bFits && (szRawName[lNameLen - 1] == '/' || szRawName[lNameLen - 1] == '\\'))
            continue;
        // Absolute names, embedded NULs and anything ModPackageNormalizePath
        // refuses (traversal, drive letters, trailing dots) are left out.
        if (!bFits || SDL_strlen(szRawName) != lNameLen || szRawName[0] == '/' || szRawName[0] == '\\' ||
            !ModPackageNormalizePath(szRawName, szName, sizeof(szName)) ||
            !ZipEntrySizesValid(lFlags, lMethod, lCompSize, lUncompSize, lLocalOffset, lFileSize)) {
            lSkipped++;
            continue;
        }
        char *pszName = SDL_strdup(szName);
        if (!pszName)
            continue;
        SZipEntry &E = pPackage->pEntries[lCount++];
        E.pszName = pszName;
        E.lMethod = lMethod;
        E.lCompressedSize = lCompSize;
        E.lUncompressedSize = lUncompSize;
        E.lLocalHeaderOffset = lLocalOffset;
    }
    SDL_free(pCd);
    pPackage->lEntryCount = lCount;
    if (lSkipped)
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "mods: %s: ignored %u unsafe or unsupported zip entr%s", pPackage->szPath,
            static_cast<unsigned>(lSkipped), lSkipped == 1 ? "y" : "ies");
    // Allow zips packed with a single wrapper folder (e.g. randomizer/mod.json).
    bool bHasRootManifest = false;
    for (uint32 i = 0; i < lCount; i++) {
        if (SDL_strcasecmp(pPackage->pEntries[i].pszName, "mod.json") == 0) {
            bHasRootManifest = true;
            break;
        }
    }
    if (!bHasRootManifest) {
        for (uint32 i = 0; i < lCount; i++) {
            const char *pszSlash = SDL_strchr(pPackage->pEntries[i].pszName, '/');
            if (pszSlash && SDL_strcasecmp(pszSlash + 1, "mod.json") == 0) {
                size_t lPrefix = static_cast<size_t>(pszSlash - pPackage->pEntries[i].pszName) + 1;
                if (lPrefix < sizeof(pPackage->szPrefix)) {
                    SDL_memcpy(pPackage->szPrefix, pPackage->pEntries[i].pszName, lPrefix);
                    pPackage->szPrefix[lPrefix] = 0;
                }
                break;
            }
        }
    }
    return true;
}

SModPackage *ModPackageOpen(const char *pszPath)
{
    if (!pszPath || !pszPath[0])
        return 0;
    SDL_PathInfo Info;
    if (!SDL_GetPathInfo(pszPath, &Info))
        return 0;
    SModPackage *pPackage = static_cast<SModPackage *>(SDL_calloc(1, sizeof(SModPackage)));
    if (!pPackage)
        return 0;
    SDL_strlcpy(pPackage->szPath, pszPath, sizeof(pPackage->szPath));
    if (Info.type == SDL_PATHTYPE_DIRECTORY) {
        pPackage->bArchive = false;
        return pPackage;
    }
    if (Info.type == SDL_PATHTYPE_FILE) {
        pPackage->bArchive = true;
        if (!ParseZipIndex(pPackage)) {
            ModPackageClose(pPackage);
            return 0;
        }
        return pPackage;
    }
    ModPackageClose(pPackage);
    return 0;
}

void ModPackageClose(SModPackage *pPackage)
{
    if (!pPackage)
        return;
    for (uint32 i = 0; i < pPackage->lEntryCount; i++)
        SDL_free(pPackage->pEntries[i].pszName);
    SDL_free(pPackage->pEntries);
    SDL_free(pPackage);
}

bool ModPackageIsArchive(const SModPackage *pPackage)
{
    return pPackage && pPackage->bArchive;
}

const char *ModPackageRootPath(const SModPackage *pPackage)
{
    return pPackage ? pPackage->szPath : "";
}

static bool DiskFilePath(const SModPackage *pPackage, const char *pszRelative, char *pszOut, size_t lOutSize)
{
    char szNorm[USER_FILE_MAX_PATH];
    if (!ModPackageNormalizePath(pszRelative, szNorm, sizeof(szNorm)))
        return false;
    int lWritten = SDL_snprintf(pszOut, lOutSize, "%s/%s", pPackage->szPath, szNorm);
    return lWritten > 0 && static_cast<size_t>(lWritten) < lOutSize;
}

bool ModPackageHasFile(const SModPackage *pPackage, const char *pszRelativePath)
{
    size_t lSize = 0;
    return ModPackageFileSize(pPackage, pszRelativePath, &lSize);
}

bool ModPackageFileSize(const SModPackage *pPackage, const char *pszRelativePath, size_t *plSize)
{
    if (!pPackage || !pszRelativePath)
        return false;
    if (pPackage->bArchive) {
        const SZipEntry *pEntry = FindZipEntry(pPackage, pszRelativePath);
        if (!pEntry)
            return false;
        if (plSize)
            *plSize = pEntry->lUncompressedSize;
        return true;
    }
    char szPath[USER_FILE_MAX_PATH];
    if (!DiskFilePath(pPackage, pszRelativePath, szPath, sizeof(szPath)))
        return false;
    SDL_PathInfo Info;
    if (!SDL_GetPathInfo(szPath, &Info) || Info.type != SDL_PATHTYPE_FILE ||
        Info.size > static_cast<Uint64>(MOD_PACKAGE_MAX_FILE_SIZE)) {
        return false;
    }
    if (plSize)
        *plSize = static_cast<size_t>(Info.size);
    return true;
}

bool ModPackageHasPrefix(const SModPackage *pPackage, const char *pszPrefix)
{
    char szNorm[USER_FILE_MAX_PATH];
    if (!pPackage || !ModPackageNormalizePath(pszPrefix, szNorm, sizeof(szNorm)))
        return false;
    if (!pPackage->bArchive) {
        char szPath[USER_FILE_MAX_PATH];
        if (!DiskFilePath(pPackage, szNorm, szPath, sizeof(szPath)))
            return false;
        SDL_PathInfo Info;
        return SDL_GetPathInfo(szPath, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY;
    }
    char szFull[USER_FILE_MAX_PATH];
    const int lWritten = SDL_snprintf(szFull, sizeof(szFull), "%s%s/", pPackage->szPrefix, szNorm);
    if (lWritten <= 0 || static_cast<size_t>(lWritten) >= sizeof(szFull))
        return false;
    for (uint32 i = 0; i < pPackage->lEntryCount; i++) {
        if (SDL_strncasecmp(pPackage->pEntries[i].pszName, szFull, static_cast<size_t>(lWritten)) == 0)
            return true;
    }
    return false;
}

static void *ReadZipEntry(const SModPackage *pPackage, const SZipEntry *pEntry, size_t *plSize)
{
    SDL_IOStream *pIo = SDL_IOFromFile(pPackage->szPath, "rb");
    if (!pIo)
        return 0;
    uint8 aLfh[ZIP_LFH_SIZE];
    if (SDL_SeekIO(pIo, pEntry->lLocalHeaderOffset, SDL_IO_SEEK_SET) < 0 ||
        SDL_ReadIO(pIo, aLfh, sizeof(aLfh)) != sizeof(aLfh) ||
        ReadU32(aLfh) != ZIP_LFH_SIG) {
        SDL_CloseIO(pIo);
        return 0;
    }
    // The local header's own name and extra lengths may differ from the
    // central directory's; the data has to fit in the archive after them.
    const uint16 lNameLen = ReadU16(aLfh + 26);
    const uint16 lExtraLen = ReadU16(aLfh + 28);
    const uint64 lDataStart = static_cast<uint64>(pEntry->lLocalHeaderOffset) + ZIP_LFH_SIZE + lNameLen + lExtraLen;
    if (lDataStart + pEntry->lCompressedSize > static_cast<uint64>(pPackage->lArchiveSize) ||
        SDL_SeekIO(pIo, static_cast<Sint64>(lDataStart), SDL_IO_SEEK_SET) < 0) {
        SDL_CloseIO(pIo);
        return 0;
    }
    const size_t lUncompressed = pEntry->lUncompressedSize;
    // One spare byte holds the trailing NUL and, while inflating, catches a
    // stream that produces more than it declared.
    uint8 *pOut = static_cast<uint8 *>(SDL_malloc(lUncompressed + 1));
    if (!pOut) {
        SDL_CloseIO(pIo);
        return 0;
    }
    if (pEntry->lMethod == ZIP_METHOD_STORED) {
        const bool bRead = !lUncompressed || SDL_ReadIO(pIo, pOut, lUncompressed) == lUncompressed;
        SDL_CloseIO(pIo);
        if (!bRead) {
            SDL_free(pOut);
            return 0;
        }
        pOut[lUncompressed] = 0;
        if (plSize)
            *plSize = lUncompressed;
        return pOut;
    }
    const size_t lCompressed = pEntry->lCompressedSize;
    uint8 *pComp = static_cast<uint8 *>(SDL_malloc(lCompressed ? lCompressed : 1));
    if (!pComp) {
        SDL_free(pOut);
        SDL_CloseIO(pIo);
        return 0;
    }
    const bool bRead = !lCompressed || SDL_ReadIO(pIo, pComp, lCompressed) == lCompressed;
    SDL_CloseIO(pIo);
    if (!bRead) {
        SDL_free(pComp);
        SDL_free(pOut);
        return 0;
    }
    z_stream Zs;
    SDL_zero(Zs);
    Zs.next_in = pComp;
    Zs.avail_in = static_cast<uInt>(lCompressed);
    Zs.next_out = pOut;
    Zs.avail_out = static_cast<uInt>(lUncompressed + 1);
    if (inflateInit2(&Zs, -MAX_WBITS) != Z_OK) {
        SDL_free(pComp);
        SDL_free(pOut);
        return 0;
    }
    const int lErr = inflate(&Zs, Z_FINISH);
    const uLong lProduced = Zs.total_out;
    inflateEnd(&Zs);
    SDL_free(pComp);
    // Exactly the declared size, and a complete stream: a short stream would
    // leave uninitialised bytes, a long one is not the file the index names.
    if (lErr != Z_STREAM_END || lProduced != static_cast<uLong>(lUncompressed)) {
        SDL_free(pOut);
        return 0;
    }
    pOut[lUncompressed] = 0;
    if (plSize)
        *plSize = lUncompressed;
    return pOut;
}

void *ModPackageReadFile(const SModPackage *pPackage, const char *pszRelativePath, size_t *plSize)
{
    if (!pPackage || !pszRelativePath)
        return 0;
    if (!pPackage->bArchive) {
        char szPath[USER_FILE_MAX_PATH];
        if (!DiskFilePath(pPackage, pszRelativePath, szPath, sizeof(szPath)))
            return 0;
        SDL_PathInfo Info;
        if (!SDL_GetPathInfo(szPath, &Info) || Info.type != SDL_PATHTYPE_FILE ||
            Info.size > static_cast<Uint64>(MOD_PACKAGE_MAX_FILE_SIZE)) {
            return 0;
        }
        size_t lSize = 0;
        void *pData = SDL_LoadFile(szPath, &lSize);
        if (!pData)
            return 0;
        if (lSize > static_cast<size_t>(MOD_PACKAGE_MAX_FILE_SIZE)) {
            SDL_free(pData);
            return 0;
        }
        if (plSize)
            *plSize = lSize;
        return pData;
    }
    const SZipEntry *pEntry = FindZipEntry(pPackage, pszRelativePath);
    if (!pEntry)
        return 0;
    return ReadZipEntry(pPackage, pEntry, plSize);
}
