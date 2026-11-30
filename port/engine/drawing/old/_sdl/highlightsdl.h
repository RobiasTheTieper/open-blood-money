#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_HIGHLIGHTSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_HIGHLIGHTSDL_H

#include "engine/drawing/old/_sdl/drawlistsdl.h"

class ZBaseGeom;

// Instinct mode's character highlights (hitman3/gui/_sdl/reprisalsdl.cpp
// chooses them; shaders/highlight.hlsl draws them).

enum {
    HIGHLIGHT_MAX = 64
};

// The characters to highlight this frame: cleared by HighlightClear, set
// before the scene is drawn. lColor is 0xRRGGBB; bThroughWalls shows the
// parts a wall hides as a silhouette; bOutlineOnly draws only a thin, faint
// outline with no glow (bystanders).
void HighlightClear();
void HighlightAdd(const ZBaseGeom *pGeom, uint32 lColor, bool bThroughWalls, bool bOutlineOnly);
// 0 to 1, a slow pulse of the outline.
void HighlightSetPulse(float fPulse);
// The character whose nearest surfaces hide the highlights behind him (47).
void HighlightSetOccluder(const ZBaseGeom *pGeom);
// Instinct's darkening of the rest of the main view (0 to 1), and how much
// more the corners darken.
void HighlightSetDim(float fDim, float fVignette);

// From the bone drawing: one character mesh just drawn, as for the shadows
// (ShadowMapRecordMesh). pOwner is the character's base geom (the owner's,
// for attached geoms); only highlighted characters are kept. pObjectToClip is
// the transform the mesh was drawn with (its depth bias included), so the
// highlight's depth matches the scene's; pRootToClip names the camera.
void HighlightRecordMesh(SDrawListSDL *pList, const ZBaseGeom *pOwner, const float *pObjectToClip, uint32 lFirstIndex, uint32 lCount,
    uint32 lFirstVertex, const float *pRootToClip);
void HighlightSuspendRecording(bool bSuspend);

// From the view's post-filter point: draws the highlights for the camera the
// meshes were recorded with, and remembers the frame's first camera for
// HighlightProject.
void HighlightFlush(SDrawListSDL *pList, const float *pRootToClip, const uint32 *pViewport);

// The last frame's main camera: a root position to the colour target's
// normalised coordinates (0 to 1, y down) and its depth. False behind the
// camera or before the first frame.
bool HighlightProject(const float *pRootPosition, float *pfU, float *pfV, float *pfDistance);
// The same camera's viewing direction and screen-right direction in root
// space (not normalised).
bool HighlightCameraAxes(float *pForward, float *pRight);

void HighlightClose(SDL_GPUDevice *pDevice);

#endif
