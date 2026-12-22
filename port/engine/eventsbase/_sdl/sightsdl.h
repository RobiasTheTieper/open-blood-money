#ifndef OPENBLOOD_PORT_ENGINE_EVENTSBASE__SDL_SIGHTSDL_H
#define OPENBLOOD_PORT_ENGINE_EVENTSBASE__SDL_SIGHTSDL_H

#include "openblood/engine_types.h"

class ZGEOM;

// What a person or a security camera sees, as ZCheckVisible holds it: from
// where, which way, how far, and the cosine of half the angle.
struct SSight {
    ZGEOM *pSeer;
    float vPos[3];
    float vDir[3];
    float fRange;
    float fCone;
    bool bBlind;
    bool bSees47;
};

// Seer number lIndex; false past the last one.
bool SightOfSeer(uint32 lIndex, SSight &Sight);

#endif
