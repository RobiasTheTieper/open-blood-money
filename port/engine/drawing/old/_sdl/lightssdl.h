#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_LIGHTSSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_LIGHTSSDL_H

#include "openblood/engine_types.h"
#include "engine/drawing/old/_ps2/calclightdot3.h"

class ZOldDrawBase;
class ZBaseGeom;
struct ZGeomDrawEntry;
struct ZMatrix;

enum {
    LIGHTS_MAX = 12,
    LIGHTS_PRETTY_MAX = 8
};

enum ELightTypeSDL {
    LIGHT_CONE = 0,
    LIGHT_POINT = 1,
    LIGHT_SQUARE = 2,
    // A bone light (LightsBoneSet): vAxis is the root-space direction
    // towards the light, vColor its colour.
    LIGHT_DIRECTIONAL = 0x10
};

struct SLightSDL {
    uint8 lType;
    // The PC's light control 0x4 (LightsPcEnvironment): see SStaticLightSDL.
    bool bAmbient;
    float vPosition[3];
    float vAxis[3];
    float vSide[3];
    float vDiffuse[3];
    float vColor[3];
    float fMultiplier;
    float fRangeOffset;
    float fRangeScale;
    float fCosFallOff;
    float fConeScale;
    uint32 lTransferColorAndFallOff;
    float fFallOff;
    float fHotSpot;
    float fAspect;
};

struct SLightSetSDL {
    bool bEnvironment;
    bool bDirectional;
    bool bEnvAmbient;
    float vEnvDirection[3];
    float vEnvDirectionColor[3];
    float vEnvAmbientColor[3];
    SLightSDL Lights[LIGHTS_MAX];
    uint32 lNrLights;
    // Advances at every LightsGather; only read as part of the bytes the PC
    // material's lighting hash covers (zoldviewpcmaterialsdl.cpp HashLighting).
    uint32 lVersion;
    // An ambient colour added to every vertex (the bone lights' ambient).
    float vAmbient[3];
};

struct SStaticLightSDL {
    uint8 lType;
    // The light goes to the ambient stream: a soft fill without a direction,
    // so no bump and no highlight of it.
    bool bAmbient;
    float vPosition[3];
    float vAxis[3];
    float vSide[3];
    float vUp[3];
    float vColor[3];
    float fRangeOffset;
    float fRangeScale;
    float fCosFallOff;
    float fConeScale;
    float fTanSide;
    float fTanUp;
    float fHotScale;
};

struct SStaticLightingSDL {
    bool bDirectional;
    bool bEnvAmbient;
    float vEnvDirection[3];
    float vEnvDirectionColor[3];
    float vEnvAmbientColor[3];
    SStaticLightSDL Lights[LIGHTS_MAX];
    uint32 lNrLights;
    float vAmbient[3];
};

struct SDot3LightingSDL {
    bool bEnvironment;
    bool bDirectional;
    float vEnvDirection[3];
    float vEnvColor1[3];
    float vEnvColor2[3];
    SDot3Light Lights[LIGHTS_MAX];
    uint32 lNrLights;
};

// Whether a light follows one of the same list (its master), which stands for
// both.
bool LightsMasterListed(ZBaseGeom *pLight, ZBaseGeom *const *ppLights, uint32 lNrLights);
void LightsGather(ZOldDrawBase *pDraw, ZGeomDrawEntry *pGeomDraw, SLightSetSDL *pSet);
void LightsEnvironment(ZGeomDrawEntry *pGeomDraw, SLightSetSDL *pSet);
// The PC lights a rigid mesh as it lights a skinned one, with v4BonesLights
// (mat.md "Effect files and vertex streams"): the three directional lights and
// the ambient CalcBoneLightSources (PC 0x4af470) gives the bone object. In
// PC-data mode a geom with bones (or drawn by an owner with bones) gets that
// set here, from the entry's DirectLights, for the PC material draw's
// per-vertex streams. False when it has none or they are not computed yet.
// bLamps as CharacterLights' (characterlightssdl.h).
bool LightsBoneSet(ZOldDrawBase *pDraw, ZGeomDrawEntry *pGeomDraw, bool bLamps, SLightSetSDL *pSet);
// The character whose bone lights a geom takes: its owner, or itself; 0 when
// neither has bones.
ZGeomDrawEntry *LightsBoneOwner(ZGeomDrawEntry *pGeomDraw);
// Whether a directional environment lights as the PC's does: playing from a
// PC installation with pc_lighting. The PC's static vertex streams (PC
// 0x0047ff10 stores the back colour and front - back; 0x0047ef40 adds the
// back colour to the ambient stream and back + (front - back) times N.L to
// the light stream) and its bone lights (CalcBoneLightSources, PC 0x4af470)
// give back + front N.L, where the PS2's give back + (front - back) N.L. The
// PC data's environments are made for the PC's sum.
bool LightsPcEnvironment();
const SLightSetSDL *LightsForGeom(const ZGeomDrawEntry *pGeomDraw);
// The geom's light set to gather into, or 0 when the cache cannot grow.
SLightSetSDL *LightsStoreForGeom(const ZGeomDrawEntry *pGeomDraw);
void LightsForgetGeom(const ZGeomDrawEntry *pGeomDraw);
void LightsCacheClear();
void LightsStaticSetup(const SLightSetSDL *pSet, const ZMatrix *pObjectToRoot, SStaticLightingSDL *pOut);
// The light at a vertex, 128 for 1.0: LightsStaticVertex cuts it to a byte as
// the PS2 does, LightsStaticVertexColor leaves it whole.
void LightsStaticVertex(const SStaticLightingSDL *pLighting, const float *pPosition, const float *pNormal, uint8 *pColor);
void LightsStaticVertexColor(const SStaticLightingSDL *pLighting, const float *pPosition, const float *pNormal, float *pColor);
// One byte of the PC's light streams: the light (128 for 1.0) times half the
// vertex colour's byte, which the PC's shader doubles. The PC rounds it to the
// nearest byte (PC 0x4a2120), but cuts it off for a mesh it merges with others
// (PcMergedMesh; cvttps2pi at PC 0x49c276). In a dim room a byte is several
// percent of the light: rounded, M08's walls were 5 % too blue and M10's road
// 4 % too bright against pictures of the PC game; cut off, M12's coach was too
// dark.
uint8 LightsStreamByte(float fLight, uint8 lPcColor, bool bMerged);
// LightsStaticVertex's light split as the PC's static vertex streams (the
// PC material draw, zoldviewpcmaterialsdl.cpp; the PC fills them in
// FUN_0049eb00 with the lighting at 0x0047ef40): a hemisphere environment as a
// light along the normal bent towards the environment's direction, a
// directional environment as the ambient plus its sun, the other lights as
// one colour from one direction (the mean of their directions weighted by
// (r + g + b) / 3), the colour divided by the cosine at this normal (at most
// doubled, 0 behind it) so that colour times N . L is their sum. Colours in
// LightsStaticVertex's units (128 = 1.0), not clamped; the direction is a unit
// vector in object space.
void LightsStaticVertexSplit(const SStaticLightingSDL *pLighting, const float *pPosition, const float *pNormal, float *pAmbient,
    float *pDirection, float *pColor);
void LightsDot3Setup(const SLightSetSDL *pSet, const ZMatrix *pObjectToRoot, SDot3LightingSDL *pOut);
void LightsDot3Vertex(const SDot3LightingSDL *pLighting, const float *pPosition, const float *pNormal, float *pDirection, float *pColor);
void LightsPrettyBuffer(ZOldDrawBase *pDraw, ZGeomDrawEntry *pGeomDraw, ZBaseGeom **pLights, uint32 lNrLights, const float *vAmbientColor, const float *vDirectionColor,
    const float *vDirection);
void LightsPrettyVertex(const uint32 *pBuffer, const float *pPosition, const float *pNormal, float *pColor);

#endif
