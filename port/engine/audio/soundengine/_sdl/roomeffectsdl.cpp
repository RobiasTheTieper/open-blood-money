// Reads the RoomEffect objects of the PC scene that matches the PS2 scene.
#include "engine/audio/soundengine/_sdl/roomeffectsdl.h"
#include "engine/system/_sdl/pczip.h"
#include "engine/system/_sdl/settingssdl.h"
#include <SDL3/SDL.h>
#include <zlib.h>

namespace {

enum {
    ROOM_EFFECT_MAX = 512,
    ROOM_NAME_MAX = 96,
    SCENE_PATH_MAX = 260,
    ZIP_END_RECORD_SIZE = 22,
    ZIP_MAX_COMMENT = 0xffff,
    ZIP_CENTRAL_HEADER_SIZE = 46,
    ZIP_LOCAL_HEADER_SIZE = 30,
    ZIP_METHOD_STORED = 0,
    ZIP_METHOD_DEFLATED = 8,
    // A scene's .SND is under 1 MB; the central directory of its zip a few KB.
    ZIP_MAX_MEMBER = 64 * 1024 * 1024,
    ZIP_MAX_DIRECTORY = 16 * 1024 * 1024,
    // The packed sound file: word 0 is the offset of its info block, which
    // has a type count at +0x0c and a type table offset at +0x70 for each of
    // the 25 object types; RoomEffect is type 7.
    SND_INFO_COUNTS = 0x0c,
    SND_INFO_OFFSETS = 0x70,
    SND_TYPE_COUNT = 25,
    SND_TYPE_ROOM_EFFECT = 7,
    // A RoomEffect's EAX properties start at +0x18: 22 words.
    SND_ROOM_EFFECT_PROPERTIES = 0x18,
    SND_ROOM_EFFECT_WORDS = 22
};

// One entry of the RoomEffect table, in table order. Several entries can
// share an object, and with it its name.
struct SNamedRoomEffect {
    char szRoom[ROOM_NAME_MAX];
    SRoomEffectSDL Effect;
    bool bValid;
};

char s_szScene[SCENE_PATH_MAX];
bool s_bLoaded;
SNamedRoomEffect *s_pEffects;
uint32 s_lEffectCount;

uint32 ReadU32(const uint8 *p)
{
    return static_cast<uint32>(p[0]) | (static_cast<uint32>(p[1]) << 8) | (static_cast<uint32>(p[2]) << 16) |
        (static_cast<uint32>(p[3]) << 24);
}

uint16 ReadU16(const uint8 *p)
{
    return static_cast<uint16>(p[0] | (p[1] << 8));
}

float ReadFloat(const uint8 *p)
{
    const uint32 lBits = ReadU32(p);
    float fValue;
    SDL_memcpy(&fValue, &lBits, sizeof(fValue));
    return fValue;
}

// The PC zip of the PS2 scene "SCENES/<folder>/<name>.whd" (PcSceneZipPath).
bool FindPcSceneZip(const char *pszScene, char *pszZip, size_t lZipSize)
{
    char szRelative[SCENE_PATH_MAX];
    const char *pszPath = SDL_strrchr(pszScene, ':');
    SDL_strlcpy(szRelative, pszPath ? pszPath + 1 : pszScene, sizeof(szRelative));
    for (char *p = szRelative; *p; p++) {
        if (*p == '\\')
            *p = '/';
    }
    const char *pszScenes = szRelative;
    while (*pszScenes == '/')
        pszScenes++;
    if (SDL_strncasecmp(pszScenes, "scenes/", 7) != 0)
        return false;
    pszScenes += 7;
    char szFolder[SCENE_PATH_MAX] = "";
    const char *pszName = SDL_strrchr(pszScenes, '/');
    if (pszName) {
        SDL_strlcpy(szFolder, pszScenes, static_cast<size_t>(pszName - pszScenes) + 1);
        pszName++;
    } else {
        pszName = pszScenes;
    }
    char szStem[SCENE_PATH_MAX];
    SDL_strlcpy(szStem, pszName, sizeof(szStem));
    char *pszDot = SDL_strrchr(szStem, '.');
    if (pszDot)
        *pszDot = 0;
    // SDL_GlobDirectory treats these as wildcards; no scene name has them.
    if (!szStem[0] || SDL_strpbrk(szStem, "*?") || SDL_strpbrk(szFolder, "*?/"))
        return false;

    char szPcFolder[SETTINGS_PATH_MAX + SCENE_PATH_MAX];
    if (!PcInstallFind(SettingsPcInstall(), "Scenes", szPcFolder, sizeof(szPcFolder)))
        return false;
    if (szFolder[0]) {
        char szSubFolder[sizeof(szPcFolder)];
        if (!PcInstallFind(szPcFolder, szFolder, szSubFolder, sizeof(szSubFolder)))
            return false;
        SDL_strlcpy(szPcFolder, szSubFolder, sizeof(szPcFolder));
    }
    char szPattern[SCENE_PATH_MAX + 8];
    SDL_snprintf(szPattern, sizeof(szPattern), "%s.zip", szStem);
    if (PcInstallFind(szPcFolder, szPattern, pszZip, lZipSize))
        return true;
    if (SDL_strlen(szStem) != 8)
        return false;
    SDL_snprintf(szPattern, sizeof(szPattern), "%s*.zip", szStem);
    return PcInstallFind(szPcFolder, szPattern, pszZip, lZipSize);
}

bool ReadAt(SDL_IOStream *pFile, Sint64 lOffset, void *pBuffer, size_t lSize)
{
    return SDL_SeekIO(pFile, lOffset, SDL_IO_SEEK_SET) >= 0 && SDL_ReadIO(pFile, pBuffer, lSize) == lSize;
}

// The first member of the zip whose name ends in pszSuffix, inflated.
uint8 *ReadZipMember(const char *pszZip, const char *pszSuffix, uint32 *plSize)
{
    SDL_IOStream *pFile = SDL_IOFromFile(pszZip, "rb");
    if (!pFile)
        return 0;
    uint8 *pResult = 0;
    uint8 *pTail = 0;
    uint8 *pDirectory = 0;
    uint8 *pPacked = 0;
    const Sint64 lFileSize = SDL_GetIOSize(pFile);
    Sint64 lTailSize = ZIP_END_RECORD_SIZE + ZIP_MAX_COMMENT;
    if (lTailSize > lFileSize)
        lTailSize = lFileSize;
    pTail = lTailSize >= ZIP_END_RECORD_SIZE ? static_cast<uint8 *>(SDL_malloc(static_cast<size_t>(lTailSize))) : 0;
    if (pTail && ReadAt(pFile, lFileSize - lTailSize, pTail, static_cast<size_t>(lTailSize))) {
        const uint8 *pEnd = 0;
        for (Sint64 i = lTailSize - ZIP_END_RECORD_SIZE; i >= 0 && !pEnd; i--) {
            if (ReadU32(pTail + i) == 0x06054b50)
                pEnd = pTail + i;
        }
        const uint32 lDirectorySize = pEnd ? ReadU32(pEnd + 12) : 0;
        const uint32 lDirectoryOffset = pEnd ? ReadU32(pEnd + 16) : 0;
        const uint32 lEntries = pEnd ? ReadU16(pEnd + 10) : 0;
        if (lDirectorySize && lDirectorySize <= ZIP_MAX_DIRECTORY)
            pDirectory = static_cast<uint8 *>(SDL_malloc(lDirectorySize));
        if (pDirectory && ReadAt(pFile, lDirectoryOffset, pDirectory, lDirectorySize)) {
            const size_t lSuffix = SDL_strlen(pszSuffix);
            uint32 lPos = 0;
            for (uint32 e = 0; e != lEntries && lPos + ZIP_CENTRAL_HEADER_SIZE <= lDirectorySize; e++) {
                const uint8 *pEntry = pDirectory + lPos;
                if (ReadU32(pEntry) != 0x02014b50)
                    break;
                const uint32 lMethod = ReadU16(pEntry + 10);
                const uint32 lPackedSize = ReadU32(pEntry + 20);
                const uint32 lSize = ReadU32(pEntry + 24);
                const uint32 lNameLength = ReadU16(pEntry + 28);
                const uint32 lNext = ZIP_CENTRAL_HEADER_SIZE + lNameLength + ReadU16(pEntry + 30) + ReadU16(pEntry + 32);
                const uint32 lLocal = ReadU32(pEntry + 42);
                const char *pszName = reinterpret_cast<const char *>(pEntry + ZIP_CENTRAL_HEADER_SIZE);
                lPos += lNext;
                if (lPos > lDirectorySize || lNameLength < lSuffix ||
                    SDL_strncasecmp(pszName + lNameLength - lSuffix, pszSuffix, lSuffix) != 0)
                    continue;
                uint8 aLocal[ZIP_LOCAL_HEADER_SIZE];
                if (lSize > ZIP_MAX_MEMBER || lPackedSize > ZIP_MAX_MEMBER || !ReadAt(pFile, lLocal, aLocal, sizeof(aLocal)) ||
                    ReadU32(aLocal) != 0x04034b50)
                    break;
                const Sint64 lData = static_cast<Sint64>(lLocal) + ZIP_LOCAL_HEADER_SIZE + ReadU16(aLocal + 26) + ReadU16(aLocal + 28);
                pPacked = static_cast<uint8 *>(SDL_malloc(lPackedSize ? lPackedSize : 1));
                pResult = static_cast<uint8 *>(SDL_malloc(lSize ? lSize : 1));
                bool bOk = pPacked && pResult && ReadAt(pFile, lData, pPacked, lPackedSize);
                if (bOk && lMethod == ZIP_METHOD_STORED) {
                    bOk = lPackedSize == lSize;
                    if (bOk)
                        SDL_memcpy(pResult, pPacked, lSize);
                } else if (bOk && lMethod == ZIP_METHOD_DEFLATED) {
                    z_stream Stream;
                    SDL_zero(Stream);
                    bOk = inflateInit2(&Stream, -MAX_WBITS) == Z_OK;
                    if (bOk) {
                        Stream.next_in = pPacked;
                        Stream.avail_in = lPackedSize;
                        Stream.next_out = pResult;
                        Stream.avail_out = lSize;
                        bOk = inflate(&Stream, Z_FINISH) == Z_STREAM_END && Stream.total_out == lSize;
                        inflateEnd(&Stream);
                    }
                } else {
                    bOk = false;
                }
                if (!bOk) {
                    SDL_free(pResult);
                    pResult = 0;
                }
                *plSize = lSize;
                break;
            }
        }
    }
    SDL_free(pPacked);
    SDL_free(pDirectory);
    SDL_free(pTail);
    SDL_CloseIO(pFile);
    return pResult;
}

// The resource name stored just before the object, NUL padded, when it names
// a room effect: its last path part, without "#roomeffect".
bool RoomNameBefore(const uint8 *pData, uint32 lObject, char *pszRoom)
{
    uint32 lEnd = lObject;
    while (lEnd && pData[lEnd - 1] == 0)
        lEnd--;
    uint32 lStart = lEnd;
    while (lStart && pData[lStart - 1] >= 0x20 && pData[lStart - 1] < 0x7f && lEnd - lStart < 512)
        lStart--;
    const char *pszName = reinterpret_cast<const char *>(pData + lStart);
    const uint32 lLength = lEnd - lStart;
    static const char s_szSuffix[] = "#roomeffect";
    const uint32 lSuffix = sizeof(s_szSuffix) - 1;
    if (lLength <= lSuffix || SDL_strncasecmp(pszName + lLength - lSuffix, s_szSuffix, lSuffix) != 0)
        return false;
    uint32 lLeaf = lLength - lSuffix;
    while (lLeaf && pszName[lLeaf - 1] != '/' && pszName[lLeaf - 1] != ':')
        lLeaf--;
    const uint32 lLeafLength = lLength - lSuffix - lLeaf;
    if (!lLeafLength || lLeafLength >= ROOM_NAME_MAX)
        return false;
    SDL_memcpy(pszRoom, pszName + lLeaf, lLeafLength);
    pszRoom[lLeafLength] = 0;
    return true;
}

void ParseRoomEffects(const uint8 *pData, uint32 lSize)
{
    if (lSize < 4)
        return;
    const uint32 lInfo = ReadU32(pData);
    if (static_cast<uint64>(lInfo) + SND_INFO_OFFSETS + SND_TYPE_COUNT * 4 > lSize)
        return;
    const uint32 lCount = ReadU32(pData + lInfo + SND_INFO_COUNTS + SND_TYPE_ROOM_EFFECT * 4);
    const uint32 lTable = ReadU32(pData + lInfo + SND_INFO_OFFSETS + SND_TYPE_ROOM_EFFECT * 4);
    if (!lCount || lCount > ROOM_EFFECT_MAX || static_cast<uint64>(lTable) + lCount * 4 > lSize)
        return;
    s_pEffects = static_cast<SNamedRoomEffect *>(SDL_calloc(lCount, sizeof(SNamedRoomEffect)));
    if (!s_pEffects)
        return;
    s_lEffectCount = lCount;
    for (uint32 i = 0; i != lCount; i++) {
        const uint32 lObject = ReadU32(pData + lTable + i * 4);
        if (static_cast<uint64>(lObject) + SND_ROOM_EFFECT_PROPERTIES + SND_ROOM_EFFECT_WORDS * 4 > lSize)
            continue;
        SNamedRoomEffect &Named = s_pEffects[i];
        if (!RoomNameBefore(pData, lObject, Named.szRoom))
            Named.szRoom[0] = 0;
        Named.bValid = true;
        const uint8 *p = pData + lObject + SND_ROOM_EFFECT_PROPERTIES;
        SRoomEffectSDL &E = Named.Effect;
        E.lEnvironment = static_cast<int32>(ReadU32(p + 0x00));
        E.fEnvironmentSize = ReadFloat(p + 0x04);
        E.fEnvironmentDiffusion = ReadFloat(p + 0x08);
        E.lRoom = static_cast<int32>(ReadU32(p + 0x0c));
        E.lRoomHF = static_cast<int32>(ReadU32(p + 0x10));
        E.lRoomLF = static_cast<int32>(ReadU32(p + 0x14));
        E.fDecayTime = ReadFloat(p + 0x18);
        E.fDecayHFRatio = ReadFloat(p + 0x1c);
        E.fDecayLFRatio = ReadFloat(p + 0x20);
        E.lReflections = static_cast<int32>(ReadU32(p + 0x24));
        E.fReflectionsDelay = ReadFloat(p + 0x28);
        E.lReverb = static_cast<int32>(ReadU32(p + 0x2c));
        E.fReverbDelay = ReadFloat(p + 0x30);
        E.fEchoTime = ReadFloat(p + 0x34);
        E.fEchoDepth = ReadFloat(p + 0x38);
        E.fModulationTime = ReadFloat(p + 0x3c);
        E.fModulationDepth = ReadFloat(p + 0x40);
        E.fAirAbsorptionHF = ReadFloat(p + 0x44);
        E.fHFReference = ReadFloat(p + 0x48);
        E.fLFReference = ReadFloat(p + 0x4c);
        E.fRoomRolloffFactor = ReadFloat(p + 0x50);
        E.lFlags = ReadU32(p + 0x54);
    }
}

void Load()
{
    s_bLoaded = true;
    if (!s_szScene[0] || !SettingsPcInstall()[0])
        return;
    char szZip[SETTINGS_PATH_MAX + SCENE_PATH_MAX];
    if (!FindPcSceneZip(s_szScene, szZip, sizeof(szZip))) {
        SDL_Log("reverb: no PC scene for %s, default rooms", s_szScene);
        return;
    }
    const uint64 lStart = SDL_GetTicksNS();
    uint32 lSize = 0;
    uint8 *pData = ReadZipMember(szZip, ".snd", &lSize);
    if (pData)
        ParseRoomEffects(pData, lSize);
    SDL_free(pData);
    SDL_Log("reverb: %u room effects from %s (%.0f ms)", s_lEffectCount, szZip,
        static_cast<double>(SDL_GetTicksNS() - lStart) / 1e6);
}

} // namespace

bool PcSceneZipPath(const char *pszWaveHeaderFile, char *pszZip, size_t lZipSize)
{
    return pszWaveHeaderFile && SettingsPcInstall()[0] && FindPcSceneZip(pszWaveHeaderFile, pszZip, lZipSize);
}

bool PcSceneSiblingPath(const char *pszZip, const char *pszExtension, char *pszPath, size_t lPathSize)
{
    char szFolder[SETTINGS_PATH_MAX + SCENE_PATH_MAX];
    SDL_strlcpy(szFolder, pszZip, sizeof(szFolder));
    char *pszSlash = SDL_strrchr(szFolder, '/');
    char *pszBackslash = SDL_strrchr(szFolder, '\\');
    if (pszBackslash > pszSlash)
        pszSlash = pszBackslash;
    if (!pszSlash)
        return false;
    *pszSlash = 0;
    char szPattern[SCENE_PATH_MAX + 8];
    SDL_strlcpy(szPattern, pszSlash + 1, sizeof(szPattern));
    char *pszDot = SDL_strrchr(szPattern, '.');
    if (!pszDot || SDL_strpbrk(szPattern, "*?"))
        return false;
    SDL_strlcpy(pszDot, pszExtension, sizeof(szPattern) - static_cast<size_t>(pszDot - szPattern));
    return PcInstallFind(szFolder, szPattern, pszPath, lPathSize);
}

uint8 *PcSceneZipMember(const char *pszZip, const char *pszSuffix, uint32 *plSize)
{
    *plSize = 0;
    return ReadZipMember(pszZip, pszSuffix, plSize);
}

void RoomEffectsSetScene(const char *pszWaveHeaderFile)
{
    RoomEffectsShutdown();
    if (pszWaveHeaderFile)
        SDL_strlcpy(s_szScene, pszWaveHeaderFile, sizeof(s_szScene));
}

int32 RoomEffectsIndexOf(const char *pszRoomName)
{
    if (!s_bLoaded)
        Load();
    if (!pszRoomName)
        return -1;
    for (uint32 i = 0; i != s_lEffectCount; i++) {
        if (s_pEffects[i].bValid && s_pEffects[i].szRoom[0] && SDL_strcasecmp(s_pEffects[i].szRoom, pszRoomName) == 0)
            return static_cast<int32>(i);
    }
    return -1;
}

const SRoomEffectSDL *RoomEffectsFind(const char *pszRoomName)
{
    const int32 lIndex = RoomEffectsIndexOf(pszRoomName);
    return lIndex >= 0 ? &s_pEffects[lIndex].Effect : 0;
}

uint32 RoomEffectsCount()
{
    if (!s_bLoaded)
        Load();
    return s_lEffectCount;
}

const SRoomEffectSDL *RoomEffectsAt(uint32 lIndex, const char **ppszRoom)
{
    if (!s_bLoaded)
        Load();
    if (lIndex >= s_lEffectCount || !s_pEffects[lIndex].bValid)
        return 0;
    *ppszRoom = s_pEffects[lIndex].szRoom;
    return &s_pEffects[lIndex].Effect;
}

void RoomEffectsShutdown()
{
    SDL_free(s_pEffects);
    s_pEffects = 0;
    s_lEffectCount = 0;
    s_bLoaded = false;
    s_szScene[0] = 0;
}
