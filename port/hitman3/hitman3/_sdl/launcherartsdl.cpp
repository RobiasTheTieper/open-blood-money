#include "hitman3/hitman3/_sdl/launcherartsdl.h"
#include "engine/drawing/old/_sdl/renderdllsdl.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/mods/_sdl/modzip.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pczip.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/pcdata/pctexture.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

namespace {

enum {
    ART_MIPS = 6,
    ART_MAX_TILES = 240,
    ART_MAX_LEVELS = 32,
    ART_MAX_SIDE = 4096
};

struct SCpuImage {
    uint32 lWidth;
    uint32 lHeight;
    uint32 lMips;
    uint32 alMipOffset[ART_MIPS];
    uint8 *pPixels; // every level, one after another
    uint32 lBytes;
};

struct SArtLayout {
    uint32 lWidth;
    uint32 lHeight;
    uint32 lTileSize;
    bool bXbox;
};

struct SArtJob {
    SDL_AtomicInt lCancel;
    SArtLayout Layout;
    SZipArchive *apArchives[LAUNCHER_ART_MISSIONS];
    SCpuImage aMissions[LAUNCHER_ART_MISSIONS];
};

struct SLevelArt {
    char szLevel[160];
    SLauncherImage Image;
};

struct SArtState {
    SDL_GPUDevice *pDevice;
    char szLoadedPath[SETTINGS_PATH_MAX];
    SDL_Thread *pWorker;
    SArtJob *pJob;
    SDL_AtomicInt lWorkerDone;
    SLauncherImage aMissions[LAUNCHER_ART_MISSIONS];
    SLevelArt aLevels[ART_MAX_LEVELS];
    int32 lNrLevels;
};

static SArtState s_Art;

struct STile {
    uint32 lId;
    uint32 lWidth;
    uint32 lHeight;
    uint8 *pPixels;
};

static int CompareTiles(const void *pA, const void *pB)
{
    const uint32 a = static_cast<const STile *>(pA)->lId;
    const uint32 b = static_cast<const STile *>(pB)->lId;
    return a < b ? -1 : (a > b ? 1 : 0);
}

static uint32 DecodeTiles(const uint8 *pTex, size_t lTexSize, const SArtLayout &Layout, STile *pTiles)
{
    uint8 *pBuffer = 0;
    size_t lSize = 0;
    SPcTexturesReport Report;
    if (!PcConvertTextures(pTex, lTexSize, &pBuffer, &lSize, &Report)) {
        SDL_Log("launcher art: textures not read: %s", Report.szError);
        return 0;
    }
    const STextureBufferHeaderPS2 *pHeader = reinterpret_cast<const STextureBufferHeaderPS2 *>(pBuffer);
    const SHandleTableEntry *pHandles = reinterpret_cast<const SHandleTableEntry *>(pBuffer + pHeader->lHandleTableOffset);
    const uint32 *pList = reinterpret_cast<const uint32 *>(pBuffer + static_cast<uint32>(pHandles[pHeader->lTextureOffsets].lOffset));
    uint32 lCount = 0;
    for (uint32 i = 0; i != pList[0] && lCount != ART_MAX_TILES; i++) {
        if (!pList[1 + i])
            continue;
        const STextureRecordPS2 *pRecord =
            reinterpret_cast<const STextureRecordPS2 *>(pBuffer + static_cast<uint32>(pHandles[pList[1 + i]].lOffset));
        if (!pRecord->lOffsetTextureData)
            continue;
        const uint32 lData = pHandles[pRecord->lOffsetTextureData].lOffset;
        if (lData >= lSize)
            continue;
        const SPcTextureBlock *pBlock = PcTextureBlock(pRecord->lFormat, pBuffer + lData, lSize - lData);
        if (!pBlock || PcTextureIsNormalMap(pBlock))
            continue;
        if (pBlock->usWidth != Layout.lTileSize)
            continue;
        if (pBlock->usHeight != Layout.lTileSize && (Layout.bXbox || pBlock->usHeight != Layout.lHeight % Layout.lTileSize))
            continue;
        STile &Tile = pTiles[lCount];
        Tile.lId = pRecord->lTextureId;
        Tile.lWidth = pBlock->usWidth;
        Tile.lHeight = pBlock->usHeight;
        Tile.pPixels = static_cast<uint8 *>(malloc(static_cast<size_t>(Tile.lWidth) * Tile.lHeight * 4));
        if (Tile.pPixels && PcTextureDecodeLevel(pBlock, 0, Tile.pPixels))
            lCount++;
        else
            free(Tile.pPixels);
    }
    free(pBuffer);
    SDL_qsort(pTiles, lCount, sizeof(STile), CompareTiles);
    return lCount;
}

static void FreeTiles(STile *pTiles, uint32 lCount)
{
    for (uint32 i = 0; i != lCount; i++)
        free(pTiles[i].pPixels);
}

// The rest of the image's mip chain from its level 0 (2x2 box filter on
// straight alpha, weighted by alpha so transparent texels do not darken
// edges).
static bool BuildImage(SCpuImage *pImage, const uint8 *pLevel0, uint32 lWidth, uint32 lHeight, uint32 lMaxMips)
{
    uint32 lBytes = 0;
    uint32 w = lWidth, h = lHeight, lMips = 0;
    for (; lMips != lMaxMips && w && h; lMips++) {
        pImage->alMipOffset[lMips] = lBytes;
        lBytes += w * h * 4;
        if (w == 1 || h == 1) {
            lMips++;
            break;
        }
        w /= 2;
        h /= 2;
    }
    pImage->pPixels = static_cast<uint8 *>(malloc(lBytes));
    if (!pImage->pPixels)
        return false;
    pImage->lWidth = lWidth;
    pImage->lHeight = lHeight;
    pImage->lMips = lMips;
    pImage->lBytes = lBytes;
    memcpy(pImage->pPixels, pLevel0, static_cast<size_t>(lWidth) * lHeight * 4);
    w = lWidth;
    h = lHeight;
    for (uint32 m = 1; m != lMips; m++) {
        const uint8 *pSrc = pImage->pPixels + pImage->alMipOffset[m - 1];
        uint8 *pDst = pImage->pPixels + pImage->alMipOffset[m];
        const uint32 lSrcW = w;
        w /= 2;
        h /= 2;
        for (uint32 y = 0; y != h; y++) {
            for (uint32 x = 0; x != w; x++) {
                uint32 aSum[3] = { 0, 0, 0 };
                uint32 lAlpha = 0;
                for (uint32 k = 0; k != 4; k++) {
                    const uint8 *p = pSrc + ((y * 2 + (k >> 1)) * lSrcW + x * 2 + (k & 1)) * 4;
                    for (uint32 c = 0; c != 3; c++)
                        aSum[c] += p[c] * p[3];
                    lAlpha += p[3];
                }
                uint8 *q = pDst + (y * w + x) * 4;
                for (uint32 c = 0; c != 3; c++)
                    q[c] = static_cast<uint8>(lAlpha ? aSum[c] / lAlpha : 0);
                q[3] = static_cast<uint8>(lAlpha / 4);
            }
        }
    }
    return true;
}

static void Layer(const SArtLayout &Layout, const STile *pTiles, uint32 lCount, uint8 *pOut, float *pfCoverage, float *pfLuma)
{
    uint64 lCovered = 0;
    uint64 lLuma = 0;
    const uint32 lColumns = Layout.lWidth / Layout.lTileSize;
    for (uint32 t = 0; t != lCount; t++) {
        const STile &Tile = pTiles[t];
        const uint32 lLeft = t % lColumns * Layout.lTileSize;
        const uint32 lTop = t / lColumns * Layout.lTileSize;
        const uint32 lRows = SDL_min(Tile.lHeight, Layout.lHeight - lTop);
        for (uint32 y = 0; y != lRows; y++) {
            const uint8 *pSrc = Tile.pPixels + y * Tile.lWidth * 4;
            uint8 *pDst = pOut ? pOut + ((lTop + y) * Layout.lWidth + lLeft) * 4 : 0;
            for (uint32 x = 0; x != Tile.lWidth; x++, pSrc += 4) {
                if (pDst) {
                    const uint32 a = pSrc[3];
                    for (uint32 c = 0; c != 3; c++)
                        pDst[c] = static_cast<uint8>((pSrc[c] * a + pDst[c] * (255 - a)) / 255);
                    pDst[3] = 255;
                    pDst += 4;
                } else if (pSrc[3] >= 128) {
                    lCovered++;
                    lLuma += (pSrc[0] * 77 + pSrc[1] * 150 + pSrc[2] * 29) >> 8;
                }
            }
        }
    }
    if (pfCoverage) {
        *pfCoverage = static_cast<float>(lCovered) / static_cast<float>(Layout.lWidth * Layout.lHeight);
        *pfLuma = lCovered ? static_cast<float>(lLuma) / static_cast<float>(lCovered) : 0.0f;
    }
}

static void BuildMission(SZipArchive *pArchive, const SArtLayout &Layout, SCpuImage *pImage)
{
    const int32 lIndex = ZipArchiveFindSuffix(pArchive, ".TEX");
    if (lIndex < 0)
        return;
    size_t lTexSize = 0;
    uint8 *pTex = static_cast<uint8 *>(ZipArchiveRead(pArchive, lIndex, &lTexSize));
    if (!pTex)
        return;
    STile aTiles[ART_MAX_TILES];
    const uint32 lTiles = DecodeTiles(pTex, lTexSize, Layout, aTiles);
    SDL_free(pTex);
    const uint32 lColumns = Layout.lWidth / Layout.lTileSize;
    const uint32 lPerLayer = lColumns * ((Layout.lHeight + Layout.lTileSize - 1) / Layout.lTileSize);
    const STile *pBackground = nullptr;
    const STile *apPortraits[ART_MAX_TILES / 4];
    uint32 lPortraits = 0;
    for (uint32 i = 0; i + lPerLayer <= lTiles;) {
        const STile *pLayer = aTiles + i;
        if (!Layout.bXbox && (pLayer[0].lHeight != 512 || pLayer[1].lHeight != 512 || pLayer[2].lHeight != 256 || pLayer[3].lHeight != 256)) {
            ++i;
            continue;
        }
        float fCoverage, fLuma;
        Layer(Layout, pLayer, lPerLayer, nullptr, &fCoverage, &fLuma);
        if (fCoverage > 0.95f) {
            if (!pBackground || (Layout.bXbox && fCoverage < 1.0f))
                pBackground = pLayer;
        } else if (fCoverage > 0.03f && fLuma > 25.0f) {
            apPortraits[lPortraits++] = pLayer;
        }
        i += lPerLayer;
    }
    uint8 *pCard = pBackground ? static_cast<uint8 *>(calloc(Layout.lWidth * Layout.lHeight, 4)) : nullptr;
    if (pCard) {
        Layer(Layout, pBackground, lPerLayer, pCard, nullptr, nullptr);
        for (uint32 i = 0; i < lPortraits; ++i)
            Layer(Layout, apPortraits[i], lPerLayer, pCard, nullptr, nullptr);
        if (BuildImage(pImage, pCard, Layout.lWidth, Layout.lHeight, ART_MIPS))
            SDL_Log("launcher art: %s: background and %u portrait%s", ZipArchiveName(pArchive, lIndex), lPortraits, lPortraits == 1 ? "" : "s");
        free(pCard);
    }
    FreeTiles(aTiles, lTiles);
}

static void FreeJob(SArtJob *pJob)
{
    if (!pJob)
        return;
    for (uint32 i = 0; i != LAUNCHER_ART_MISSIONS; i++) {
        ZipArchiveClose(pJob->apArchives[i]);
        free(pJob->aMissions[i].pPixels);
    }
    free(pJob);
}

static void RunJob(SArtJob *pJob)
{
    for (uint32 i = 0; i != LAUNCHER_ART_MISSIONS; i++) {
        if (SDL_GetAtomicInt(&pJob->lCancel))
            break;
        if (pJob->apArchives[i])
            BuildMission(pJob->apArchives[i], pJob->Layout, &pJob->aMissions[i]);
    }
}

static int SDLCALL WorkerThread(void *pArg)
{
    RunJob(static_cast<SArtJob *>(pArg));
    SDL_SetAtomicInt(&s_Art.lWorkerDone, 1);
    return 0;
}

static void Release(SLauncherImage *pImage)
{
    if (pImage->pTexture && s_Art.pDevice)
        SDL_ReleaseGPUTexture(s_Art.pDevice, pImage->pTexture);
    SDL_zerop(pImage);
}

static void ReleaseAll()
{
    for (uint32 i = 0; i != LAUNCHER_ART_MISSIONS; i++)
        Release(&s_Art.aMissions[i]);
}

static void Upload(SDL_GPUDevice *pDevice, SDL_GPUCommandBuffer *pCmd, const SCpuImage &Image, SLauncherImage *pOut)
{
    if (!Image.pPixels)
        return;
    SDL_GPUTextureCreateInfo Info;
    SDL_zero(Info);
    Info.type = SDL_GPU_TEXTURETYPE_2D;
    Info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    Info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    Info.width = Image.lWidth;
    Info.height = Image.lHeight;
    Info.layer_count_or_depth = 1;
    Info.num_levels = Image.lMips;
    SDL_GPUTexture *pTexture = SDL_CreateGPUTexture(pDevice, &Info);
    if (!pTexture)
        return;
    SDL_GPUTransferBufferCreateInfo TransferInfo;
    SDL_zero(TransferInfo);
    TransferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    TransferInfo.size = Image.lBytes;
    SDL_GPUTransferBuffer *pTransfer = SDL_CreateGPUTransferBuffer(pDevice, &TransferInfo);
    void *pMap = pTransfer ? SDL_MapGPUTransferBuffer(pDevice, pTransfer, false) : 0;
    if (!pMap) {
        if (pTransfer)
            SDL_ReleaseGPUTransferBuffer(pDevice, pTransfer);
        SDL_ReleaseGPUTexture(pDevice, pTexture);
        return;
    }
    memcpy(pMap, Image.pPixels, Image.lBytes);
    SDL_UnmapGPUTransferBuffer(pDevice, pTransfer);
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCmd);
    for (uint32 m = 0; m != Image.lMips; m++) {
        SDL_GPUTextureTransferInfo Src;
        SDL_zero(Src);
        Src.transfer_buffer = pTransfer;
        Src.offset = Image.alMipOffset[m];
        SDL_GPUTextureRegion Dst;
        SDL_zero(Dst);
        Dst.texture = pTexture;
        Dst.mip_level = m;
        Dst.w = SDL_max(Image.lWidth >> m, 1u);
        Dst.h = SDL_max(Image.lHeight >> m, 1u);
        Dst.d = 1;
        SDL_UploadToGPUTexture(pCopy, &Src, &Dst, false);
    }
    SDL_EndGPUCopyPass(pCopy);
    SDL_ReleaseGPUTransferBuffer(pDevice, pTransfer);
    pOut->pTexture = pTexture;
    pOut->lWidth = Image.lWidth;
    pOut->lHeight = Image.lHeight;
}

static void UploadJob(const SArtJob *pJob)
{
    SDL_GPUCommandBuffer *pCmd = SDL_AcquireGPUCommandBuffer(s_Art.pDevice);
    if (!pCmd)
        return;
    for (uint32 i = 0; i != LAUNCHER_ART_MISSIONS; i++)
        Upload(s_Art.pDevice, pCmd, pJob->aMissions[i], &s_Art.aMissions[i]);
    SDL_SubmitGPUCommandBuffer(pCmd);
}

static void PollWorker()
{
    if (!s_Art.pWorker || !SDL_GetAtomicInt(&s_Art.lWorkerDone))
        return;
    SDL_WaitThread(s_Art.pWorker, 0);
    s_Art.pWorker = 0;
    UploadJob(s_Art.pJob);
    FreeJob(s_Art.pJob);
    s_Art.pJob = 0;
}

static void WaitAndClear()
{
    if (s_Art.pWorker) {
        // Don't hold up mission launch decoding the remaining thumbnails.
        SDL_SetAtomicInt(&s_Art.pJob->lCancel, 1);
        SDL_WaitThread(s_Art.pWorker, 0);
    }
    s_Art.pWorker = 0;
    FreeJob(s_Art.pJob);
    s_Art.pJob = 0;
    SDL_SetAtomicInt(&s_Art.lWorkerDone, 0);
}

} // namespace

void LauncherArtInit(SDL_GPUDevice *pDevice)
{
    SDL_zero(s_Art);
    s_Art.pDevice = pDevice;
}

void LauncherArtShutdown()
{
    WaitAndClear();
    ReleaseAll();
    for (int32 i = 0; i != s_Art.lNrLevels; i++)
        Release(&s_Art.aLevels[i].Image);
    SDL_zero(s_Art);
}

void LauncherArtEnsureLoaded(const char *pszGamePath, const char *const *apszFolders, int32 lCount, bool bSync)
{
    if (!s_Art.pDevice)
        return;
    PollWorker();
    if (!pszGamePath)
        pszGamePath = "";
    if (SDL_strcmp(pszGamePath, s_Art.szLoadedPath) == 0)
        return;
    WaitAndClear();
    ReleaseAll();
    SDL_strlcpy(s_Art.szLoadedPath, pszGamePath, sizeof(s_Art.szLoadedPath));
    if (!pszGamePath[0] || !DiscOpen(pszGamePath) || !DiscIsPcInstall() || !DiscDirectory()[0]) {
        DiscClose();
        return;
    }
    SArtJob *pJob = static_cast<SArtJob *>(calloc(1, sizeof(SArtJob)));
    char szScenes[SETTINGS_PATH_MAX];
    if (pJob && PcInstallFind(DiscDirectory(), "Scenes", szScenes, sizeof(szScenes))) {
        pJob->Layout = DiscIsXbox360() ? SArtLayout{ 1280, 720, 256, true } : SArtLayout{ 1024, 768, 512, false };
        char szFolder[SETTINGS_PATH_MAX], szZip[SETTINGS_PATH_MAX];
        for (int32 i = 0; i < lCount && i < LAUNCHER_ART_MISSIONS; i++) {
            if (apszFolders[i] && apszFolders[i][0] && PcInstallFind(szScenes, apszFolders[i], szFolder, sizeof(szFolder)) &&
                PcInstallFind(szFolder, "Loader_Sequence.zip", szZip, sizeof(szZip)))
                pJob->apArchives[i] = ZipArchiveOpen(szZip);
        }
    }
    DiscClose();
    if (!pJob)
        return;
    if (!bSync) {
        SDL_SetAtomicInt(&s_Art.lWorkerDone, 0);
        s_Art.pWorker = SDL_CreateThread(WorkerThread, "obm_art", pJob);
        if (s_Art.pWorker) {
            s_Art.pJob = pJob;
            return;
        }
    }
    // Captures and single-threaded builds (including WebAssembly).
    RunJob(pJob);
    UploadJob(pJob);
    FreeJob(pJob);
}

bool LauncherArtMission(int32 lSlot, SLauncherImage *pImage)
{
    PollWorker();
    if (lSlot < 0 || lSlot >= LAUNCHER_ART_MISSIONS || !s_Art.aMissions[lSlot].pTexture)
        return false;
    *pImage = s_Art.aMissions[lSlot];
    return true;
}

bool LevelPictureLoad(SDL_GPUDevice *pDevice, const SModLevelDef &Level, SLauncherImage *pImage)
{
    SDL_zerop(pImage);
    if (!pDevice || !Level.szPicture[0])
        return false;
    size_t lSize = 0;
    void *pPng = nullptr;
    for (int32 i = 0; i < ModManagerActiveOrderCount() && !pPng; i++) {
        const SModInfo *pMod = ModManagerActiveOrderGet(i);
        if (pMod && !SDL_strcmp(pMod->szId, Level.szModId))
            pPng = ModPackageReadFile(pMod->pPackage, Level.szPicture, &lSize);
    }
    SDL_Surface *pLoaded = pPng ? SDL_LoadPNG_IO(SDL_IOFromConstMem(pPng, lSize), true) : nullptr;
    SDL_free(pPng);
    SDL_Surface *pPixels = pLoaded && pLoaded->w <= ART_MAX_SIDE && pLoaded->h <= ART_MAX_SIDE ? SDL_ConvertSurface(pLoaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(pLoaded);
    SCpuImage Image;
    SDL_zero(Image);
    if (pPixels && pPixels->pitch == pPixels->w * 4)
        BuildImage(&Image, static_cast<const uint8 *>(pPixels->pixels), pPixels->w, pPixels->h, ART_MIPS);
    SDL_DestroySurface(pPixels);
    SDL_GPUCommandBuffer *pCmd = Image.pPixels ? SDL_AcquireGPUCommandBuffer(pDevice) : nullptr;
    if (pCmd) {
        Upload(pDevice, pCmd, Image, pImage);
        SDL_SubmitGPUCommandBuffer(pCmd);
    }
    free(Image.pPixels);
    if (!pImage->pTexture)
        SDL_Log("mods: cannot show the picture %s of level %s", Level.szPicture, Level.szId);
    return pImage->pTexture != nullptr;
}

bool LauncherArtLevel(const SModLevelDef &Level, SLauncherImage *pImage)
{
    if (!Level.szPicture[0])
        return false;
    char szLevel[sizeof(SLevelArt::szLevel)];
    SDL_snprintf(szLevel, sizeof(szLevel), "%s/%s", Level.szModId, Level.szId);
    int32 lFound = 0;
    while (lFound != s_Art.lNrLevels && SDL_strcmp(s_Art.aLevels[lFound].szLevel, szLevel))
        lFound++;
    if (lFound == s_Art.lNrLevels) {
        if (lFound == ART_MAX_LEVELS)
            return false;
        s_Art.lNrLevels++;
        SDL_strlcpy(s_Art.aLevels[lFound].szLevel, szLevel, sizeof(szLevel));
        LevelPictureLoad(s_Art.pDevice, Level, &s_Art.aLevels[lFound].Image);
    }
    *pImage = s_Art.aLevels[lFound].Image;
    return pImage->pTexture != nullptr;
}
