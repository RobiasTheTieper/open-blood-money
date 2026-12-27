#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_LAYERPASSESSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_LAYERPASSESSDL_H

// The PC draws an opaque surface several times (its layers): "Ambient", then
// "Lighting" once for each lamp a character has of his own, then the shadows
// multiply the picture, and "Reflection" and "Illuminate" are added on top.
// The port draws Ambient, Reflection and Illuminate at once. With the PC's
// lighting rules (LightsPcEnvironment) the main picture's opaque calls are
// remembered here and drawn again at the shadows (ShadowMapFlush,
// ZOldViewSDL::DrawPostFilter): the characters' for each lamp before them, the
// reflecting and glowing materials' after them, or after all the blended
// geometry for those of the blended surfaces.

#include "engine/drawing/old/_sdl/drawlistsdl.h"

class ZBaseGeom;
struct ZGeomDrawEntry;
struct SPcMaterialExtension;

// A character's opaque call, or that of something he carries.
struct SLayerMeshSDL {
    // The character's entry.
    const ZGeomDrawEntry *pKey;
    uint32 lCall;
    // Row vectors.
    float ObjectToRoot[16];
    float vEyeRoot[3];
    // The material's colour (v4DiffuseColor), and what of the PC material's
    // rim light and translucency it has (the shader's Terms.w), for a call of
    // the bone draw. Its vertices hold normals in place of colours; for one
    // lit per vertex, lNormals is the first of a second copy that does.
    float vDiffuse[3];
    float fSkinTerms;
    uint32 lNormals;
    bool bNormalCopy;
    // The call's uniforms and textures are a PC material's (pcmaterialsdl.h).
    bool bTerms;
    // SkinCloth's Cloth class.
    bool bCloth;
};

// Whether a character's surface gets his lamps' light from their own passes:
// everything he wears, blended or not (hair, feathers), but what only darkens.
bool LayerTakesLamps(const SDrawStateSDL &State);
void LayerRecordCharacter(SDrawListSDL *pList, const SLayerMeshSDL &Mesh);

// SkinCloth has the class Skin with a subsurface colour, Cloth with a rim
// light and without one.
bool LayerIsCloth(const SPcMaterialExtension *pExt);

// A caster's tile of the shadow atlas (shadowmapsdl.cpp), as his lamp reads it.
struct SLampTileSDL {
    SDL_GPUTexture *pAtlas;
    // Root space to the atlas's u and v, over the third row's distance along
    // the light (column vectors).
    float RootToTile[3][4];
    // That distance of the caster's centre, which the stored depths start at.
    float fCasterDepth;
    // The tile's lowest and highest u and v.
    float vTile[4];
    // The width and height in the atlas of the PC's own tile.
    float vPcTile[2];
};

// Adds a lamp's light to the character pEntry; pTile 0 without his shadow on
// himself.
void LayerDrawLamp(SDrawListSDL *pList, const ZBaseGeom *pLight, const ZBaseGeom *pCaster, ZGeomDrawEntry *pEntry, const SLampTileSDL *pTile);

// Whether lCalls more calls can be remembered for LayerDrawAdded.
bool LayerAddedRoom(SDrawListSDL *pList, uint32 lCalls);
// What the PC draws before its last layers, and those (PCLAYER_BLENDED).
enum ELayerAdded {
    LAYER_ADDED_OPAQUE,
    LAYER_ADDED_BLENDED
};
// The calls from lFirstCall on have left out their reflection and
// illumination (their uniforms' Switches hold LAYER_ADDED_LATER).
void LayerRecordAdded(SDrawListSDL *pList, uint32 lFirstCall, const void *pCamera, ELayerAdded eGroup);
// Adds them, for the calls recorded with pCamera in that group.
void LayerDrawAdded(SDrawListSDL *pList, const void *pCamera, ELayerAdded eGroup);

static const float LAYER_ADDED_LATER = 2.0f;

#endif
