#ifndef OPENBLOOD_INCLUDE_ENGINE_DRAWING_OLD__PS2_BONEMATFIXPS2_H
#define OPENBLOOD_INCLUDE_ENGINE_DRAWING_OLD__PS2_BONEMATFIXPS2_H

#include "openblood/engine_types.h"
struct ZBone;
struct ZMatrix;

void VU0ExecBoneMats(const ZBone *pBones, const float *pInverse, ZMatrix *pDeform, uint32 lNrBones);

#endif
