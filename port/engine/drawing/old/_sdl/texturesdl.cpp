#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/drawing/old/_sdl/renderdllsdl.h"
#include "engine/drawing/old/_sdl/texturedecodesdl.h"
#include "engine/drawing/old/_sdl/texturepacksdl.h"
#include "engine/drawing/old/_sdl/texturemipsdl.h"
#include "engine/system/_sdl/settingssdl.h"

static SDL_GPUTexture **s_apLiveTextures;
static uint32 s_lNrLiveTextures;
static uint32 s_lLiveTextureCapacity;

static void TrackTexture(SDL_GPUTexture *pTexture)
{
    if (s_lNrLiveTextures == s_lLiveTextureCapacity) {
        s_lLiveTextureCapacity = s_lLiveTextureCapacity ? s_lLiveTextureCapacity * 2 : 256;
        s_apLiveTextures = static_cast<SDL_GPUTexture **>(SDL_realloc(s_apLiveTextures, s_lLiveTextureCapacity * sizeof(SDL_GPUTexture *)));
    }
    s_apLiveTextures[s_lNrLiveTextures++] = pTexture;
}

static void UntrackTexture(SDL_GPUTexture *pTexture)
{
    for (uint32 i = 0; i != s_lNrLiveTextures; i++) {
        if (s_apLiveTextures[i] == pTexture) {
            s_apLiveTextures[i] = s_apLiveTextures[--s_lNrLiveTextures];
            return;
        }
    }
}

void TextureReleaseAll(SDL_GPUDevice *pDevice)
{
    for (uint32 i = 0; i != s_lNrLiveTextures; i++)
        SDL_ReleaseGPUTexture(pDevice, s_apLiveTextures[i]);
    s_lNrLiveTextures = 0;
}

uint32 TextureLiveCount()
{
    return s_lNrLiveTextures;
}

static uint8 *DecodeImage(const ZTextureSDL *pTexture, STextureImageSDL *pImage)
{
    SDL_zerop(pImage);
    uint32 lSize = TextureDecodedSize(pTexture->m_pRecord);
    if (!lSize)
        return 0;
    uint8 *pPixels = static_cast<uint8 *>(SDL_malloc(lSize));
    STextureDecoded Decoded;
    if (!DecodeTexture(pTexture->m_pRecord, pTexture->m_pBuffer, &Decoded, pPixels) || Decoded.lMipCount > TEXTURE_MAX_MIPS) {
        SDL_free(pPixels);
        return 0;
    }
    pImage->lWidth = Decoded.lWidth;
    pImage->lHeight = Decoded.lHeight;
    pImage->lLevels = Decoded.lMipCount;
    pImage->lSize = Decoded.lSize;
    pImage->bLinear = Decoded.bMagLinear;
    for (uint32 i = 0; i != Decoded.lMipCount; i++) {
        pImage->LevelWidth[i] = Decoded.aMips[i].lWidth;
        pImage->LevelHeight[i] = Decoded.aMips[i].lHeight;
        pImage->LevelOffset[i] = Decoded.aMips[i].lOffset;
    }
    // Every draw path samples with normalised coordinates (mesh ST times
    // fUVScale, sprite UVs in 0..1), so a replacement of another size needs
    // no change to the geometry; the sampler picks from its mip chain.
    STextureImageSDL Replacement;
    uint8 *pReplacement = TexturePackReplace(pTexture, pImage, pPixels, &Replacement);
    if (pReplacement) {
        SDL_free(pPixels);
        *pImage = Replacement;
        return pReplacement;
    }
    // Most of the disc's textures have a single level, which shimmers when
    // drawn small at a high render scale. Normal maps keep theirs: the dot3
    // pass reads them as (nx, ny, nz, w).
    if (Settings().bMipmaps && !Decoded.bNormalMap)
        pPixels = TextureGenerateMips(pPixels, pImage);
    return pPixels;
}

uint8 *TextureDecodeImage(ZTextureBase *pTexture, STextureImageSDL *pImage)
{
    ZTextureSDL *pSdl = static_cast<ZTextureSDL *>(pTexture);
    if (!pSdl || !pSdl->m_pRecord) {
        SDL_zerop(pImage);
        return 0;
    }
    return DecodeImage(pSdl, pImage);
}

SDL_GPUTexture *TextureForDraw(SDrawListSDL *pList, ZTextureBase *pBase, bool *pLinear)
{
    ZTextureSDL *pTexture = static_cast<ZTextureSDL *>(pBase);
    *pLinear = true;
    if (!pTexture || !pTexture->m_pRecord)
        return 0;
    if (pTexture->m_lGpuState == TEXTURE_STATE_READY) {
        *pLinear = pTexture->m_bGpuLinear;
        return pTexture->m_pGpuTexture;
    }
    if (pTexture->m_lGpuState == TEXTURE_STATE_FAILED)
        return 0;
    STextureUploadsSDL *pUploads = pList->pTextureUploads;
    if (pUploads->lNrPending == TEXTURE_MAX_UPLOADS)
        return 0;
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    STextureUploadSDL *pUpload = &pUploads->Pending[pUploads->lNrPending];
    uint8 *pPixels = DecodeImage(pTexture, &pUpload->Image);
    if (!pPixels) {
        pTexture->m_lGpuState = TEXTURE_STATE_FAILED;
        return 0;
    }
    pUpload->pTexture = GpuCreateTexture2D(pDevice, pUpload->Image.lWidth, pUpload->Image.lHeight, pUpload->Image.lLevels);
    pUpload->pTransfer = pUpload->pTexture ? GpuCreateUploadBuffer(pDevice, pPixels, pUpload->Image.lSize) : 0;
    SDL_free(pPixels);
    if (!pUpload->pTransfer) {
        SDL_Log("texture %s: %s", pTexture->Name(), SDL_GetError());
        if (pUpload->pTexture)
            SDL_ReleaseGPUTexture(pDevice, pUpload->pTexture);
        pTexture->m_lGpuState = TEXTURE_STATE_FAILED;
        return 0;
    }
    pUploads->lNrPending++;
    TrackTexture(pUpload->pTexture);
    pTexture->m_pGpuTexture = pUpload->pTexture;
    pTexture->m_bGpuLinear = pUpload->Image.bLinear;
    pTexture->m_lGpuState = TEXTURE_STATE_READY;
    *pLinear = pTexture->m_bGpuLinear;
    return pTexture->m_pGpuTexture;
}

void TextureRelease(SDL_GPUDevice *pDevice, ZTextureSDL *pTexture)
{
    if (pTexture->m_pGpuTexture && pDevice) {
        UntrackTexture(pTexture->m_pGpuTexture);
        SDL_ReleaseGPUTexture(pDevice, pTexture->m_pGpuTexture);
    }
    pTexture->m_pGpuTexture = 0;
    pTexture->m_lGpuState = TEXTURE_STATE_NONE;
}

void TextureUploadPending(SDrawListSDL *pList, SDL_GPUCopyPass *pCopy)
{
    STextureUploadsSDL *pUploads = pList->pTextureUploads;
    for (uint32 i = 0; i != pUploads->lNrPending; i++) {
        STextureUploadSDL *pUpload = &pUploads->Pending[i];
        for (uint32 lLevel = 0; lLevel != pUpload->Image.lLevels; lLevel++) {
            GpuUploadTextureLevel(pCopy, pUpload->pTransfer, pUpload->Image.LevelOffset[lLevel], pUpload->pTexture, lLevel, 0,
                pUpload->Image.LevelWidth[lLevel], pUpload->Image.LevelHeight[lLevel]);
        }
        SDL_ReleaseGPUTransferBuffer(pList->pGpu->pDevice, pUpload->pTransfer);
    }
    pUploads->lNrPending = 0;
}
