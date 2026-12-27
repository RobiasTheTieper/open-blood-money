#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_PCMATERIALSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_PCMATERIALSDL_H

// The PC Standard and SkinCloth materials in PC-data mode with pc_shading
// (zoldviewpcmaterialsdl.cpp, port/shaders/pcmaterial.hlsl). Static and rigid
// meshes draw through ZOldViewSDL::DrawPcMaterial; skinned ones keep the bone
// draw (zoldviewbonessdl.cpp), which asks PcSkinMaterialSetup for the
// program, the uniforms and the extra textures.

#include "engine/drawing/old/_sdl/drawlistsdl.h"

struct SPrims;
struct ZMatrix;

enum {
    PCMAT_EXTRA_TEXTURES = 8
};

// Vertex uniform rows (SDrawUniformsSDL::Material; pcmaterial.hlsl).
enum EPcMaterialVertexUniform {
    PCMAT_V_OBJECT_TO_ROOT = 0,     // four rows (mload44)
    PCMAT_V_EYE_ROOT = 4,
    PCMAT_V_EYE_OBJECT = 5,
    PCMAT_V_WOBBLE = 6,
    PCMAT_V_WOBBLE2 = 7,
    PCMAT_V_FADE_DIST = 8,
    PCMAT_V_FADE_ANGLE = 9,
    PCMAT_V_TECHNIQUE = 10,
    PCMAT_V_REFLECTION = 11
};

// Fragment uniform rows (SFragmentUniformsSDL::Material; pcmaterial.hlsl).
enum EPcMaterialUniform {
    PCMAT_U_SPECULAR = 0,
    PCMAT_U_REFLECTION = 1,
    PCMAT_U_ILLUMINATION = 2,
    PCMAT_U_BUMP_SCALE = 3,
    PCMAT_U_PARALLAX = 4,
    PCMAT_U_SWITCHES = 5,
    PCMAT_U_SWITCHES2 = 6,
    PCMAT_U_TERMS = 7,
    PCMAT_U_RIM_LIGHT = 8,
    PCMAT_U_SUB_SURFACE = 9,
    PCMAT_U_TECHNIQUE = 10,
    PCMAT_U_REFRACTION = 11,
    PCMAT_U_FRESNEL = 12,
    PCMAT_U_MIRROR = 13,
    PCMAT_U_ANISO = 14,
    PCMAT_U_SKIN = 15
};

void PcMaterialCacheClose();
bool PcMaterialRefractionMask(const SFragmentUniformsSDL &Fragment);
EDrawAlphaFailSDL PcMaterialOpaqueVariant(const SFragmentUniformsSDL &Fragment);

// A prim's strips were rewritten after it was decoded (the cloth's
// SetPrimExtraData, MeshChanged): its next draw decodes them again.
void PcMaterialMeshChanged(const SPrims *pPrim);

// A prim instance left view (ZOldDrawSDL::PrimInstanceFree) or its address
// goes to a new one: give up its lit vertices.
struct ZPrimInstDrawEntry;
void PcMaterialForgetInstance(const ZPrimInstDrawEntry *pInstance);

// When pMeshRecord (a bone strips record) carries the PC material terms:
// switches pState to the pcskin program, fills the material rows of the
// uniforms (the eye in object space from pEyeRoot and pObject) and the eight
// extra textures and samplers, and returns true. The caller adds the bone
// lights (SFragmentUniformsSDL::Bone*) and passes the skinned normal in the
// vertex colour, as for the per-pixel character lighting.
bool PcSkinMaterialSetup(SDrawListSDL *pList, const SPrims *pMeshRecord, const ZMatrix *pObject, const float *pEyeRoot, SDrawUniformsSDL *pVertex,
    SFragmentUniformsSDL *pFragment, SDrawStateSDL *pState, SDL_GPUTexture **apExtra, uint32 *alSamplers);

// A cube map of white, for a program that samples one a call does not have.
SDL_GPUTexture *PcMaterialWhiteCube(SDL_GPUDevice *pDevice);

// The PC material terms a dot3, bone strips or plain strips record carries
// in PC-data mode (pcmaterialfx.h), or 0.
struct SPcMaterialExtension;
const SPcMaterialExtension *PcMaterialExtension(const SPrims *pPrim);

// The priority and rank of a converted record's material (mat.md "Draw
// priority"); false for a record without one (the disc's, a water patch, the
// marks the game makes in play).
bool PcDrawOrder(const SPrims *pPrim, uint32 *plPriority, uint32 *plRank);

// Whether the PC merges the record's mesh with others (PCORDER_MERGED).
bool PcMergedMesh(const SPrims *pPrim);

// The view's layers (ZSortEntry::Layer) for the PC's draw order. The PC sorts
// by rank alone within each of its passes; the layers part the passes, and
// keep the places of what the PS2's engine draws in between: 6 the static
// shadow meshes, 7 the break for the character shadows, 15 wires and splines,
// 22 sprites, 23 the post filter.
enum EPcDrawLayer {
    PCLAYER_OPAQUE = 3,
    PCLAYER_BACKDROP = 4,
    PCLAYER_DECALS = 5,
    PCLAYER_CUTOUTS = 8,
    PCLAYER_CHARACTERS = 9,
    // The Refraction pass, over a copy of all of the above.
    PCLAYER_GLASS = 17,
    PCLAYER_WATER = 18,
    // The reflections and illumination of all of the above come before it.
    PCLAYER_BLENDED = 19
};
uint32 PcDrawLayer(const SPrims *pPrim, uint32 lPriority);

#endif
