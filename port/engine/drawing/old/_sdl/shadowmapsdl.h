#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_SHADOWMAPSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_SHADOWMAPSDL_H

#include "engine/drawing/old/_sdl/drawlistsdl.h"

class ZBaseGeom;

// Character shadows (Settings().lShadowDetail, bSoftShadows, bSelfShadows),
// drawn where the PS2 version draws its projected character shadows:
// ZOldDrawBase::HandleShadows calls DrawShadow for up to eight caster and
// light pairs after the views' opaque geometry (the shadow break).

// A mesh of a character, or of something he carries, that the main pass drew:
// his shadows draw it again from their light without skinning it twice.
struct SShadowMeshSDL {
    // The character's geom draw entry (the owner for attached geoms).
    const void *pKey;
    // Row vectors.
    float ObjectToRoot[16];
    // The indexed call it was drawn with.
    uint32 lFirstIndex;
    uint32 lCount;
    uint32 lFirstVertex;
    uint32 lNrVertices;
    // Its buffers of SDrawPcMaterialVertexSDL and 16-bit indices with their
    // object-space bounds, or 0 for the draw list's vertices, which are read
    // for the bounds.
    SDL_GPUBuffer *pVertexBuffer;
    SDL_GPUBuffer *pIndexBuffer;
    float vLow[3];
    float vHigh[3];
    // A blended mesh's texture, which cuts it out of the shadow; 0 without.
    SDL_GPUTexture *pTexture;
    SDL_GPUSampler *pSampler;
    float vScroll[2];
    // Something carried: it casts its shadow in the character's tile but does
    // not widen it.
    bool bCarried;
};

// pRootToClip and pCameraPosition describe the camera that drew it (the first
// of the frame is the one shadows are drawn for); pViewport is its view's
// logical area.
void ShadowMapRecordMesh(SDrawListSDL *pList, const SShadowMeshSDL &Mesh, const float *pRootToClip, const float *pCameraPosition,
    const uint32 *pViewport);

// The calls from lFirstCall on drew a geom of the scenery in the main picture
// that receives the shadows of the pairs in lPairs (ShadowMapDraw's lReceivers):
// they are drawn on it once more. Only what writes depth and does not blend.
void ShadowMapRecordReceiver(SDrawListSDL *pList, uint32 lFirstCall, const float *pObjectToRoot, uint32 lPairs);

// Whether a camera is the one shadows are drawn for, or becomes it.
bool ShadowMapClaimCamera(SDrawListSDL *pList, const float *pRootToClip, const float *pCameraPosition, const uint32 *pViewport);

// Whether character shadows are on and can be drawn.
bool ShadowMapReady(SDrawListSDL *pList);

// One caster and light pair, kept until ShadowMapFlush. pCasterKey is the
// caster's geom draw entry. HandleShadows runs at the shadow break, before the
// characters (sorted after it) are drawn. lReceivers is the pair's bit in
// ShadowMapRecordReceiver's lPairs: the shadow falls on those meshes, by the
// PC's rules. With 0 it falls on whatever is behind the caster.
void ShadowMapDraw(SDrawListSDL *pList, const ZBaseGeom *pLight, const ZBaseGeom *pCaster, const void *pCasterKey, float fAlpha, uint32 lReceivers);

// From the view's post-filter point, once its characters are drawn: draws
// each pair's tile, the lamps that light the characters on their own
// (layerpassessdl.cpp), accumulates the shadows into the mask and multiplies
// the picture by it. Only for the camera the meshes were recorded with;
// pViewport is its view's logical area. bKeepMask: the mask is read after it
// was applied (ShadowMapKeySources).
void ShadowMapFlush(SDrawListSDL *pList, const float *pRootToClip, const uint32 *pViewport, bool bKeepMask);

// After the camera's ShadowMapFlush: the two textures that hold what the PC has
// in its one shadow buffer, 1 - (1 - static) x (1 - mask), or 0 for one the
// camera drew nothing into. The mask counts only if ShadowMapMaskDrawn says so
// when it is read.
void ShadowMapKeySources(SDrawListSDL *pList, const float *pRootToClip, SDL_GPUTexture **ppStatic, SDL_GPUTexture **ppMask);
bool ShadowMapMaskDrawn();

// Begins a render pass on the shadow mask (cleared by the frame's first),
// scissored to the view's area, for passes that add to it before it is
// applied: the PC's projected static shadows (staticprojectionsdl.cpp).
SDL_GPURenderPass *ShadowMapBeginMask(SDL_GPUCommandBuffer *pCommands, const uint32 *pViewport);

// Draw the PC's static shadows into the texture the character shadow pass
// reads for this camera. Fall back to the temporary target when unused.
// bKeep: the post filter reads it too, also with the character shadows off.
SDL_GPUTexture *ShadowMapStaticTarget(SDrawListSDL *pList, const float *pRootToClip, bool bKeep);

// Mirror reflections draw characters through the same path with the
// reflected camera; they are not recorded.
void ShadowMapSuspendRecording(bool bSuspend);
bool ShadowMapRecordingSuspended();

void ShadowMapClose(SDL_GPUDevice *pDevice);

#endif
