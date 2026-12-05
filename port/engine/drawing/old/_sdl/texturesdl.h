#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_TEXTURESDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_TEXTURESDL_H

#include "engine/drawing/old/_sdl/drawlistsdl.h"
#include "engine/drawing/old/_sdl/texturedecodesdl.h"

struct ZTextureSDL;
class ZTextureBase;

enum {
    TEXTURE_MAX_UPLOADS = 512
};

enum ETextureStateSDL {
    TEXTURE_STATE_NONE = 0,
    TEXTURE_STATE_READY = 1,
    TEXTURE_STATE_FAILED = 2
};

struct STextureImageSDL {
    uint32 lWidth;
    uint32 lHeight;
    uint32 lLevels;
    uint32 LevelWidth[TEXTURE_MAX_MIPS];
    uint32 LevelHeight[TEXTURE_MAX_MIPS];
    uint32 LevelOffset[TEXTURE_MAX_MIPS];
    uint32 lSize;
    bool bLinear;
    bool bClampU;
    bool bClampV;
};

struct STextureUploadSDL {
    SDL_GPUTransferBuffer *pTransfer;
    SDL_GPUTexture *pTexture;
    STextureImageSDL Image;
};

struct STextureUploadsSDL {
    STextureUploadSDL Pending[TEXTURE_MAX_UPLOADS];
    uint32 lNrPending;
};

SDL_GPUTexture *TextureForDraw(SDrawListSDL *pList, ZTextureBase *pTexture, bool *pLinear);
// The RGBA8 levels TextureForDraw uploads (with a texture pack's replacement
// and generated mips), malloc'd, or 0; for textures drawn another way (the PC
// material's cube maps, pcmaterialsdl.cpp).
uint8 *TextureDecodeImage(ZTextureBase *pTexture, STextureImageSDL *pImage);
void TextureRelease(SDL_GPUDevice *pDevice, ZTextureSDL *pTexture);
void TextureUploadPending(SDrawListSDL *pList, SDL_GPUCopyPass *pCopy);
void TextureReleaseAll(SDL_GPUDevice *pDevice);
uint32 TextureLiveCount();

#endif
