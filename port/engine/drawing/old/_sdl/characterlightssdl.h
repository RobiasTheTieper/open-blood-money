#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_CHARACTERLIGHTSSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_CHARACTERLIGHTSSDL_H

// The PC version's lights on characters (with LightsPcEnvironment). A
// character is lit by three directional lights and an ambient colour that sum
// up every light around him, and the lamps that cast his shadow are taken out
// of that sum and drawn on him once each, per pixel and with his own shadow on
// himself (layerpassessdl.cpp): the PC's "Ambient" and "Lighting" layers.

#include "openblood/engine_types.h"

class ZBaseGeom;
class ZOldDrawBase;
struct SLightInfo;
struct SPrimLight;
struct ZGeomDrawEntry;

// The PC's CalcBoneLightSources (PC 0x4af470) for a character's draw entry,
// without the frame's lamps when bWithoutLamps. pfTotal (may be 0) gets the sum
// of every light's red, green and blue, the lamps' included.
void CharacterLightsCompute(ZOldDrawBase *pDraw, ZGeomDrawEntry *pEntry, bool bWithoutLamps, SLightInfo *pOut, float *pfTotal);

// How much of a lamp whose record is pLight reaches a character through the
// level's static shadows (PC 0x491150, g_vBoneShadowMultiplier).
float CharacterLightShare(ZGeomDrawEntry *pEntry, const SPrimLight *pLight);

// The frame's lamps, best first: a light and the character it lights on its
// own. CharacterLampsBegin forgets the last frame's.
enum {
    CHARACTER_LAMPS_MAX = 16
};

void CharacterLampsBegin();
void CharacterLampsAdd(const ZBaseGeom *pLight, const ZBaseGeom *pCaster, ZGeomDrawEntry *pEntry);
bool CharacterLampListed(const ZBaseGeom *pLight, const ZBaseGeom *pCaster);
bool CharacterHasLamps(const ZGeomDrawEntry *pEntry);
// Lamp lLamp, its light, character and entry; false past the last.
bool CharacterLamp(uint32 lLamp, const ZBaseGeom **ppLight, const ZBaseGeom **ppCaster, ZGeomDrawEntry **ppEntry);

// The sum CharacterLightsCompute's pfTotal gets, of lights that are at hand.
float CharacterLightsTotal(const SLightInfo *pLights);
// The lights to draw a character (or what he carries) with: in the picture the
// lamps are drawn in (bLamps) those left without them, elsewhere all of them.
// pfTotal as CharacterLightsCompute's.
const SLightInfo *CharacterLights(ZOldDrawBase *pDraw, ZGeomDrawEntry *pEntry, bool bLamps, float *pfTotal);

#endif
