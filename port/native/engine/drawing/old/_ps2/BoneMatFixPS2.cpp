#include "engine/drawing/old/_ps2/BoneMatFixPS2.h"
#include "engine/zstdlib/zcameraspace.h"
#include "engine/drawing/zbonemodifybase.h"
#include "engine/zstdlib/zmath.h"

void VU0ExecBoneMats(const ZBone *pBones, const float *pInverse, ZMatrix *pDeform, uint32 lNrBones)
{
    for (uint32 i = 0; i < lNrBones; i++, pInverse += 12) {
        ZMatrix result;
        vmmul(result.m0[0], pInverse + 6, pBones[i]._Mat);
        vmmul(result.m0[1], pInverse + 3, pBones[i]._Mat);
        vmmul(result.m0[2], pInverse, pBones[i]._Mat);
        for (int c = 0; c < 3; c++)
            result.p0[c] = pBones[i]._Pos[c] + pInverse[9] * pBones[i]._Mat[6 + c] + pInverse[10] * pBones[i]._Mat[3 + c] + pInverse[11] * pBones[i]._Mat[c];
        pDeform[i] = result;
    }
}
