#include "engine/mods/_sdl/modanimations.h"
#include "engine/animation/animation.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/geomsbase/zroom.h"
#include "engine/mods/_sdl/modanimfile.h"
#include "engine/mods/_sdl/modmanager.h"
#include "hitman3/characters/hm3actor.h"
#include "hitman3/characters/zhitman3.h"
#include <SDL3/SDL.h>

namespace {

enum {
    // Where the mods' places start in every scene of the game, the largest of
    // which has under 2,000 animations. Saved games hold these numbers.
    FIRST_PLACE = 4096,
    PLACES = 2048,              // a power of two
    MAX_ANIMATIONS = 1024,
    MAX_FILES = 512,
    MAX_PATH_NAME = 128,
    MAX_FILE_SIZE = 64 * 1024 * 1024,
    // The bit reader looks past the last bit.
    STREAM_PADDING = 16
};

const char s_szFolder[] = "animations";

struct SPlace {
    char szName[MAX_PATH_NAME + MOD_ANIM_MAX_NAME + 2];     // "" for a free place
    int32 lInFile;              // which animation of the file
    bool bAlone;                // the file has no other
    bool bLive;
};

struct SFiles {
    char aszNames[MAX_FILES][MAX_PATH_NAME];
    int32 lCount;
    uint64 lStamp;
};

struct {
    Animation::Manager *pManager;
    Animation::Header *pHeaders;
    int32 lFirst;               // index of the first place
    SPlace *pPlaces;            // 0 until a mod has animations
    int32 lLive;
    uint8 *pData;               // the scene's streams and the mods' behind them, or 0
    int64 lSceneData;
    int64 lData;
    int32 lNoMetaKeys;          // offset of an empty meta key record, or -1
    uint64 lStamp;
} s_Anims;

uint32 Hash(const char *psz)
{
    uint32 h = 2166136261u;
    for (; *psz; psz++)
        h = (h ^ static_cast<uint8>(SDL_tolower(static_cast<uint8>(*psz)))) * 16777619u;
    return h;
}

Animation::Header *PlaceHeader(int32 i)
{
    return s_Anims.pHeaders + s_Anims.lFirst + i;
}

// What an empty place holds: an animation that moves nothing, for a saved game
// that names one no mod has any more.
void ClearPlace(int32 i)
{
    static char s_szMissing[] = "missing animation of a mod";
    Animation::Header *pHeader = PlaceHeader(i);
    SDL_zerop(pHeader);
    pHeader->m_Frames = 2;
    pHeader->m_RealFPS = 25;
    pHeader->m_StateOffset = pHeader->m_QuatOffset = pHeader->m_GroundOffset = pHeader->m_PoseDataOffset = -1;
    pHeader->m_MetaDataOffset = SDL_max(s_Anims.lNoMetaKeys, 0);
    pHeader->m_BlendFrames = 8.0f;
    pHeader->m_Name = s_szMissing;
}

int32 PlaceOf(const Animation::Header *pHeader)
{
    if (!pHeader || !s_Anims.pHeaders || pHeader < PlaceHeader(0) || pHeader >= PlaceHeader(PLACES))
        return -1;
    return static_cast<int32>(pHeader - PlaceHeader(0));
}

int32 ClaimPlace(const char *pszName)
{
    const uint32 lStart = Hash(pszName);
    int32 lFree = -1;
    for (uint32 i = 0; i < PLACES; i++) {
        const int32 lPlace = static_cast<int32>((lStart + i) & (PLACES - 1));
        const SPlace &Place = s_Anims.pPlaces[lPlace];
        if (!SDL_strcasecmp(Place.szName, pszName))
            return lPlace;
        if (!Place.szName[0]) {
            lFree = lPlace;
            break;
        }
    }
    return lFree;
}

int SDLCALL ComparePaths(const void *a, const void *b)
{
    return SDL_strcasecmp(static_cast<const char *>(a), static_cast<const char *>(b));
}

// The active mods' files, sorted, each once, and a stamp of their dates.
SFiles *ListFiles()
{
    struct SWalk {
        SFiles *pFiles;
        const SModInfo *pMod;
    } Walk = { static_cast<SFiles *>(SDL_calloc(1, sizeof(SFiles))), 0 };
    if (!Walk.pFiles)
        return 0;
    for (int32 i = 0; i < ModManagerActiveOrderCount(); i++) {
        Walk.pMod = ModManagerActiveOrderGet(i);
        if (!Walk.pMod || !Walk.pMod->pPackage)
            continue;
        ModPackageFiles(
            Walk.pMod->pPackage, s_szFolder, [](void *pUser, const char *pszFile) {
                const SWalk &Walk = *static_cast<SWalk *>(pUser);
                SFiles &Files = *Walk.pFiles;
                const size_t lLength = SDL_strlen(pszFile);
                if (lLength < 5 || SDL_strcasecmp(pszFile + lLength - 4, ".anm"))
                    return;
                char szName[MAX_PATH_NAME];
                if (SDL_snprintf(szName, sizeof(szName), "%s/%s", s_szFolder, pszFile) >= MAX_PATH_NAME || SDL_strchr(pszFile, '#')) {
                    SDL_Log("mods: %s/%s: invalid file name (too long, or has a #)", s_szFolder, pszFile);
                    return;
                }
                if (!Walk.pMod->bArchive) {
                    char szPath[USER_FILE_MAX_PATH];
                    SDL_PathInfo Info;
                    SDL_snprintf(szPath, sizeof(szPath), "%s/%s", Walk.pMod->szPath, szName);
                    if (SDL_GetPathInfo(szPath, &Info))
                        Files.lStamp += (static_cast<uint64>(Info.modify_time) * 1099511628211ULL + Info.size) ^ Hash(szPath);
                }
                for (int32 i = 0; i < Files.lCount; i++)
                    if (!SDL_strcasecmp(Files.aszNames[i], szName))
                        return;
                if (Files.lCount < MAX_FILES)
                    SDL_strlcpy(Files.aszNames[Files.lCount++], szName, MAX_PATH_NAME);
                else
                    SDL_Log("mods: %s: could not load it, there are more than %d animation files", szName, static_cast<int>(MAX_FILES)); }, &Walk);
    }
    SDL_qsort(Walk.pFiles->aszNames, Walk.pFiles->lCount, MAX_PATH_NAME, ComparePaths);
    return Walk.pFiles;
}

int32 FindSceneId(void *, bool bPose, const char *pszName)
{
    Animation::ZNameList &Names = bPose ? s_Anims.pManager->m_PoseNames : s_Anims.pManager->m_BoneNames;
    return Names.GetId(pszName, -1);
}

// Room for lSize more bytes of streams behind the scene's, or -1.
int64 AddData(int64 lSize)
{
    const int64 lAt = (s_Anims.lData + 3) & ~static_cast<int64>(3);
    const int64 lEnd = lAt + lSize;
    if (lEnd + STREAM_PADDING > SDL_MAX_SINT32)
        return -1;
    uint8 *pData = static_cast<uint8 *>(SDL_realloc(s_Anims.pData, static_cast<size_t>(lEnd + STREAM_PADDING)));
    if (!pData)
        return -1;
    if (!s_Anims.pData)
        SDL_memcpy(pData, s_Anims.pManager->m_Data, static_cast<size_t>(s_Anims.lSceneData));
    SDL_memset(pData + s_Anims.lData, 0, static_cast<size_t>(lEnd + STREAM_PADDING - s_Anims.lData));
    s_Anims.pData = pData;
    s_Anims.pManager->m_Data = pData;
    s_Anims.lData = lEnd;
    return lAt;
}

bool AddAnimation(const SModAnimFile &File, const SModAnimClip &Clip, const char *pszFile, int32 lInFile)
{
    static const int32 s_alMasks[MOD_ANIM_STREAMS] = { Animation::HEADERMASK_HasState, Animation::HEADERMASK_HasQuats, 0,
        Animation::HEADERMASK_HasPose };
    char szName[sizeof(SPlace::szName)];
    SDL_snprintf(szName, sizeof(szName), "%s#%s", pszFile, Clip.pszName);
    const int32 lPlace = s_Anims.lLive < MAX_ANIMATIONS ? ClaimPlace(szName) : -1;
    if (lPlace < 0) {
        SDL_Log("mods: %s: could not add it, there are more than %d animations", szName, static_cast<int>(MAX_ANIMATIONS));
        return false;
    }
    SPlace &Place = s_Anims.pPlaces[lPlace];
    if (Place.bLive) {
        SDL_Log("mods: %s: invalid, the file has two animations of that name", szName);
        return false;
    }
    int64 lSize = 0;
    for (uint32 lStream : Clip.alSizes)
        lSize += (lStream + 3) & ~3u;
    const int64 lAt = AddData(lSize);
    if (lAt < 0) {
        SDL_Log("mods: %s: could not add it, out of memory", szName);
        return false;
    }
    SDL_strlcpy(Place.szName, szName, sizeof(Place.szName));
    Place.lInFile = lInFile;
    Place.bAlone = File.lCount == 1;
    Place.bLive = true;
    s_Anims.lLive++;

    ClearPlace(lPlace);
    Animation::Header *pHeader = PlaceHeader(lPlace);
    int32 *const apOffsets[MOD_ANIM_STREAMS] = { &pHeader->m_StateOffset, &pHeader->m_QuatOffset, &pHeader->m_GroundOffset,
        &pHeader->m_PoseDataOffset };
    int64 lStream = lAt;
    for (int32 i = 0; i < MOD_ANIM_STREAMS; i++) {
        if (!Clip.apStreams[i])
            continue;
        ModAnimFileCopyStream(&File, &Clip, i, s_Anims.pData + lStream, FindSceneId, 0);
        *apOffsets[i] = static_cast<int32>(lStream);
        pHeader->m_Mask |= s_alMasks[i];
        lStream += (Clip.alSizes[i] + 3) & ~3u;
    }
    pHeader->m_States = static_cast<int16>(Clip.lStates);
    pHeader->m_Frames = static_cast<int16>(Clip.lFrames);
    pHeader->m_Size = static_cast<int32>(lSize);
    pHeader->m_BlendFrames = Clip.fBlendFrames;
    SDL_memcpy(pHeader->m_CycleDist, Clip.vCycle, sizeof(pHeader->m_CycleDist));
    if (Clip.bMoves)
        pHeader->m_Mask |= Animation::HEADERMASK_GroundAnimated;
    if (Clip.bUpperBody) {
        pHeader->m_Mask |= Animation::HEADERMASK_UpperBody;
        pHeader->m_OldControl |= Animation::OLDCONTROL_UpperBody;
    }
    pHeader->m_Name = Place.szName;
    return true;
}

void LoadFile(const char *pszFile)
{
    size_t lSize = 0;
    if (!ModVfsSize(pszFile, &lSize) || lSize > MAX_FILE_SIZE) {
        SDL_Log("mods: %s: could not read it, or it is too large", pszFile);
        return;
    }
    uint8 *pBytes = static_cast<uint8 *>(ModVfsReadFile(pszFile, &lSize));
    if (!pBytes) {
        SDL_Log("mods: %s: could not read it", pszFile);
        return;
    }
    SModAnimFile File;
    if (!ModAnimFileOpen(pBytes, lSize, &File))
        SDL_Log("mods: %s: invalid animation file: %s", pszFile, File.szError);
    else
        for (int32 i = 0; i < File.lCount; i++) {
            SModAnimClip Clip;
            if (ModAnimFileClip(&File, i, &Clip))
                AddAnimation(File, Clip, pszFile, i);
            else
                SDL_Log("mods: %s: invalid animation: %s", pszFile, File.szError);
        }
    SDL_free(pBytes);
}

void LoadFiles(const SFiles &Files)
{
    s_Anims.lStamp = Files.lStamp;
    s_Anims.lData = s_Anims.lSceneData;
    s_Anims.lLive = 0;
    if (!s_Anims.pPlaces) {
        if (!Files.lCount)
            return;
        s_Anims.pPlaces = static_cast<SPlace *>(SDL_calloc(PLACES, sizeof(SPlace)));
        if (!s_Anims.pPlaces)
            return;
    }
    // A name keeps its place while the scene runs, also when it goes and comes back.
    for (int32 i = 0; i < PLACES; i++)
        if (s_Anims.pPlaces[i].bLive) {
            s_Anims.pPlaces[i].bLive = false;
            ClearPlace(i);
        }
    if (Files.lCount && s_Anims.lNoMetaKeys < 0) {
        SDL_Log("mods: could not add animations to this scene: it has no place for one without events");
        return;
    }
    for (int32 i = 0; i < Files.lCount; i++)
        LoadFile(Files.aszNames[i]);
    if (s_Anims.lLive)
        SDL_Log("mods: %d animation(s) of mods in this scene", static_cast<int>(s_Anims.lLive));
}

void Clamp(Animation::ActiveAnimation *pActive)
{
    const float fLast = static_cast<float>(pActive->header->m_Frames - 1);
    pActive->startFrame = SDL_clamp(pActive->startFrame, 0.0f, fLast);
    pActive->endFrame = SDL_clamp(pActive->endFrame, 0.0f, fLast);
    pActive->frame = SDL_clamp(pActive->frame, 0.0f, fLast);
}

} // namespace

Animation::Header *ModAnimationsAllocate(int32 lCount)
{
    // The scene that used these is gone.
    SDL_free(s_Anims.pHeaders);
    SDL_free(s_Anims.pPlaces);
    SDL_free(s_Anims.pData);
    SDL_zero(s_Anims);
    s_Anims.lFirst = SDL_max(lCount, static_cast<int32>(FIRST_PLACE));
    s_Anims.pHeaders = static_cast<Animation::Header *>(SDL_calloc(s_Anims.lFirst + PLACES, sizeof(Animation::Header)));
    return s_Anims.pHeaders;
}

void ModAnimationsLoad(Animation::Manager *pManager, Animation::Header *pHeaders)
{
    s_Anims.pManager = pManager;
    s_Anims.lSceneData = pManager->m_Pos;
    s_Anims.lNoMetaKeys = -1;
    if (pManager->m_pMetaKeyData)
        for (int32 i = 0; i < pManager->m_Animcount && s_Anims.lNoMetaKeys < 0; i++)
            if (!pManager->GetMetaKeyDataLength(pHeaders[i].m_MetaDataOffset))
                s_Anims.lNoMetaKeys = pHeaders[i].m_MetaDataOffset;
    for (int32 i = 0; i < PLACES; i++)
        ClearPlace(i);
    if (SFiles *pFiles = ListFiles()) {
        LoadFiles(*pFiles);
        SDL_free(pFiles);
    }
}

void ModAnimationsRestored(Animation::ActiveAnimation *pActive)
{
    const int32 lPlace = PlaceOf(pActive->header);
    if (lPlace < 0)
        return;
    Clamp(pActive);
    // One that is gone ends at once, so that the person goes on to the next.
    if (!s_Anims.pPlaces || !s_Anims.pPlaces[lPlace].bLive)
        pActive->mode = (pActive->mode & ~Animation::ePlayMode) | Animation::eOnce;
}

void ModAnimationsRefresh()
{
    if (!s_Anims.pManager || Animation::manager != s_Anims.pManager)
        return;
    SFiles *pFiles = ListFiles();
    if (!pFiles)
        return;
    if (pFiles->lCount || s_Anims.lLive)
        LoadFiles(*pFiles);
    SDL_free(pFiles);
    if (!s_Anims.pPlaces || !g_pEngineData || !g_pEngineData->m_pRoot)
        return;
    for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase; g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
        ZGEOM *pGeom = pBase->m_pExtraGeom;
        if (!pGeom || (!IsGeomType<ZHitman3>(pGeom) && !IsGeomType<ZHM3Actor>(pGeom)))
            continue;
        Animation::Model *pModel = static_cast<ZLNKOBJ *>(pGeom)->GetAnimationModel();
        if (!pModel || !pModel->m_Valid)
            continue;
        for (Animation::ActiveAnimation &Active : pModel->m_ActiveAnims)
            if (Active.mode & Animation::ePlayMode)
                ModAnimationsRestored(&Active);
    }
}

void ModAnimationsWatch()
{
    if (!s_Anims.pManager)
        return;
    SFiles *pFiles = ListFiles();
    const bool bChanged = pFiles && pFiles->lStamp != s_Anims.lStamp;
    SDL_free(pFiles);
    if (bChanged) {
        SDL_Log("mods: animations changed, reading them again");
        ModAnimationsRefresh();
    }
}

Animation::Header *ModAnimationFind(const char *pszName)
{
    const size_t lFolder = sizeof(s_szFolder) - 1;
    if (!s_Anims.lLive || !pszName || SDL_strncasecmp(pszName, s_szFolder, lFolder) || pszName[lFolder] != '/')
        return 0;
    const char *pszClip = SDL_strchr(pszName, '#');
    const size_t lFile = SDL_strlen(pszName);
    for (int32 i = 0; i < PLACES; i++) {
        const SPlace &Place = s_Anims.pPlaces[i];
        if (!Place.bLive)
            continue;
        if (pszClip ? !SDL_strcasecmp(Place.szName, pszName)
                    : !Place.lInFile && !SDL_strncasecmp(Place.szName, pszName, lFile) && Place.szName[lFile] == '#')
            return PlaceHeader(i);
    }
    return 0;
}

void ModAnimationsVisit(void (*pVisit)(void *, const char *pszName), void *pUser)
{
    if (!s_Anims.lLive)
        return;
    for (int32 i = 0; i < PLACES; i++) {
        const SPlace &Place = s_Anims.pPlaces[i];
        if (!Place.bLive)
            continue;
        char szName[sizeof(Place.szName)];
        SDL_strlcpy(szName, Place.szName, sizeof(szName));
        if (Place.bAlone)
            *SDL_strchr(szName, '#') = 0;
        pVisit(pUser, szName);
    }
}
