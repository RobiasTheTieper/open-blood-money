#include "engine/drawing/old/_ps2/BoneParentMatPS2.h"
#include "engine/animation/animation.h"
#include "engine/drawing/zbonemodifybase.h"
#include "engine/zstdlib/zmath.h"

static void BoneFromQuatAndParent(ZBone *pBone, const ZBone *pParent)
{
    ZBoneQuat local;
    memcpy(&local, pBone, sizeof(local));
    const float *pQuat = local.m_vQuat;
    float fX = pQuat[0];
    float fY = pQuat[1];
    float fZ = pQuat[2];
    float fW = pQuat[3];
    const float *pPosition = local.m_vPosition;
    float lengthSquared = fW * fW + fX * fX + fY * fY + fZ * fZ;
    float fScale = lengthSquared == 0.0f ? 0.0f : 2.0f / lengthSquared;
    float scaledX = fX * fScale;
    float scaledY = fY * fScale;
    float scaledZ = fZ * fScale;
    float fXX = scaledX * fX;
    float fYY = scaledY * fY;
    float fZZ = scaledZ * fZ;
    float fXY = scaledY * fX;
    float fXZ = scaledZ * fX;
    float fYZ = scaledZ * fY;
    float fXW = scaledX * fW;
    float fYW = scaledY * fW;
    float fZW = scaledZ * fW;
    float vLocalX[3] = { 1.0f - fYY - fZZ, fXY + fZW, fXZ - fYW };
    float vLocalY[3] = { fXY - fZW, 1.0f - fXX - fZZ, fYZ + fXW };
    float vLocalZ[3] = { fXZ + fYW, fYZ - fXW, 1.0f - fXX - fYY };
    ZBone Result;
    vmmul(&Result._Mat[3], vLocalY, pParent->_Mat);
    vmmul(&Result._Mat[0], vLocalZ, pParent->_Mat);
    for (int c = 0; c < 3; c++) {
        Result._Mat[6 + c] = vLocalX[2] * pParent->_Mat[c] + vLocalX[1] * pParent->_Mat[3 + c] + vLocalX[0] * pParent->_Mat[6 + c];
        Result._Pos[c] = pParent->_Pos[c] + pPosition[0] * pParent->_Mat[6 + c] + pPosition[1] * pParent->_Mat[3 + c] + pPosition[2] * pParent->_Mat[c];
    }
    *pBone = Result;
}

void VU0ExecParentBoneMatsSafe(ZBone *pBones, const uint32 *pParentOffsets, uint32 lNrBones)
{
    for (uint32 i = 0; i != lNrBones; i++) {
        const ZBone *pParent = pBones + pParentOffsets[i] / sizeof(ZBone);
        BoneFromQuatAndParent(&pBones[i + 1], pParent);
    }
}
