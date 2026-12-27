#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_WATERSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_WATERSDL_H

#include "openblood/engine_types.h"
// ZPrimInstDrawEntry and ZGeomDrawEntry, which the engine declares both as
// classes and as structs: a forward declaration here would mismatch one.
#include "engine/drawing/old/zolddrawbase.h"

struct SPrims;
struct SWaterPatchInst;
struct ZSortEntry;
struct SDrawListSDL;
struct SDrawStateSDL;
class ZOldDrawIdListMirrorGroup;
class ZCameraViewEntrySDL;

enum {
    WATER_PRIM_TYPE = 11
};

// The steps of a mirror surface (DrawMirror, and the water mirror groups
// drawn with the stencil, DrawWaterMirrorGroup): a stencil mask in the fog
// colour, depth cleared inside it, and after the reflected view the
// surface's depth restored and the stencil cleared.
enum EMirrorStepSDL {
    MIRROR_STEP_MASK = 0,
    MIRROR_STEP_CLEAR_DEPTH = 1,
    MIRROR_STEP_RESTORE = 2
};

bool WaterPatchCreate(ZPrimInstDrawEntry *pPrimInstDrawEntry, ZGeomDrawEntry *pGeomDrawEntry, const SPrims *pPrim);
void WaterPatchFree(ZPrimInstDrawEntry *pPrimInstDrawEntry);
SWaterPatchInst *WaterPatchFind(const ZPrimInstDrawEntry *pPrimInstDrawEntry);
// PC-data mode: sizes ZWaterManager for every water patch of the scene's
// chains (the engine counts only chain roots); once per level.
void WaterEnsureManager();
// A water mirror group's sub-list in this frame's sort list (DrawMirrors).
void WaterRecordMirrorGroup(ZOldDrawIdListMirrorGroup *pGroup, const ZSortEntry *pEntries, uint32 lNrEntries);
// Copies the colour target to the reflection target.
void WaterCopyReflection(SDrawListSDL *pList);
// Begin the PC glass mask with a copy of the picture and zero alpha.
void BeginRefractionMask(SDrawListSDL *pList);
// The colour the PC clears its reflection target with: the camera's
// background colour (zoldviewmirrorsdl.cpp).
uint32 WaterReflectionClearColor(ZCameraViewEntrySDL *pCamera);
// The draw state of a mirror surface step (zoldviewmirrorsdl.cpp).
void MirrorSurfaceState(SDrawStateSDL *pState, uint32 lStep);

#endif
