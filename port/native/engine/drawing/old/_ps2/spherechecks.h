#ifndef OPENBLOOD_INCLUDE_ENGINE_DRAWING_OLD__PS2_SPHERECHECKS_H
#define OPENBLOOD_INCLUDE_ENGINE_DRAWING_OLD__PS2_SPHERECHECKS_H

#include "openblood/engine_types.h"

struct ZExitViewEntry;

void doSpeedCheck(void *pBVols, int32 iNumBVols, const void *pCamPlanes, ZExitViewEntry *pExits, int iNExits, void *pResults, float *m0, float *p0, const char *pRoomName);

#endif
