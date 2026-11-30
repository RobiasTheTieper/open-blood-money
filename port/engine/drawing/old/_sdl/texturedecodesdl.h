#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_TEXTUREDECODESDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_TEXTUREDECODESDL_H

#include "openblood/engine_types.h"

struct STextureRecordPS2;

// The disc's textures have at most 6 levels; the PC version's full chains
// (PcConvertTextures) have up to 11.
enum {
    TEXTURE_MAX_MIPS = 12
};

enum ETexturePsm {
    TEXTURE_PSM_CT32 = 0x00,
    TEXTURE_PSM_T8 = 0x13,
    TEXTURE_PSM_T4 = 0x14
};

enum ETextureMipFilter {
    TEXTURE_MIP_NONE = 0,
    TEXTURE_MIP_NEAREST = 1,
    TEXTURE_MIP_LINEAR = 2
};

struct STextureMip {
    uint32 lWidth;
    uint32 lHeight;
    uint32 lOffset;
};

struct STextureDecoded {
    uint32 lWidth;
    uint32 lHeight;
    uint32 lMipCount;
    uint32 lSize;
    ETexturePsm ePsm;
    STextureMip aMips[TEXTURE_MAX_MIPS];
    bool bMagLinear;
    bool bMinLinear;
    ETextureMipFilter eMipFilter;
    uint32 lLodShift;
    float fLodBias;
    bool bNormalMap;
};

uint32 TextureDecodedSize(const STextureRecordPS2 *pRecord);
bool DecodeTexture(const STextureRecordPS2 *pRecord, const char *pBuffer, STextureDecoded *pOut, uint8 *pPixels);

#endif
