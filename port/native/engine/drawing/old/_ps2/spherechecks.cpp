#include "engine/drawing/old/zoldviewbase.h"
#include "engine/drawing/old/_ps2/zolddrawps2.h"
#include "engine/drawing/old/_ps2/zoldviewps2.h"
#include "engine/drawing/old/_ps2/spherechecks.h"
#include "engine/drawing/old/zoldviewentry.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zstdlib/zcameraspace.h"
#include "engine/system/abs.h"
#include "openblood/crt.h"

#pragma STDC FP_CONTRACT OFF

enum {
    CAMERA_PLANE_COUNT = 6,
    EXIT_PLANE_COUNT = 4,
    MAX_TRANSFERRED_EXITS = 24,
    VOLUMES_PER_RESULT_WORD = 32
};

enum EVolumeVisibility {
    VOLUME_VISIBLE = 0,
    VOLUME_SPHERE_OUTSIDE = 1,
    VOLUME_HIDDEN = 2
};

struct SViewPlanes {
    float Camera[CAMERA_PLANE_COUNT][4];
    float Exits[MAX_TRANSFERRED_EXITS][EXIT_PLANE_COUNT][4];
    int32 lNrExits;
};

static bool IsNegative(float fValue)
{
    uint32 lBits;
    memcpy(&lBits, &fValue, sizeof(lBits));
    return (lBits >> 31) != 0;
}

static float RowDot(const float *pRow, const float *pVector)
{
    return pRow[0] * pVector[0] + pRow[1] * pVector[1] + pRow[2] * pVector[2];
}

static float OffsetDot(float fOffset, const float *pVector, const float *pColumn)
{
    float fSum = 0.0f;
    fSum += fOffset;
    fSum += pVector[0] * pColumn[0];
    fSum += pVector[1] * pColumn[1];
    fSum += pVector[2] * pColumn[2];
    return fSum;
}

static void RowTimesTranspose(float *pOut, const float *pRow, const float *pMatrix)
{
    pOut[0] = RowDot(&pMatrix[6], pRow);
    pOut[1] = RowDot(&pMatrix[3], pRow);
    pOut[2] = RowDot(&pMatrix[0], pRow);
}

static void TransferCameraPlane(float *pOut, const float *pPlane, const float *m0, const float *p0)
{
    RowTimesTranspose(pOut, pPlane, m0);
    pOut[3] = OffsetDot(pPlane[3], p0, pPlane);
}

static void TransferExitPlane(float *pOut, const Vec3 *pNormal, const float *m0, const float *p0)
{
    float Normal[3] = { pNormal->x, pNormal->y, pNormal->z };
    RowTimesTranspose(pOut, Normal, m0);
    pOut[3] = RowDot(p0, Normal);
}

static void TransferCamAndExits(SViewPlanes *pPlanes, const float *pCameraPlanes, const ZExitViewEntry *pExit, int32 lNrExits,
    const float *m0, const float *p0)
{
    for (int32 i = 0; i < CAMERA_PLANE_COUNT; i++) {
        TransferCameraPlane(pPlanes->Camera[i], &pCameraPlanes[i * 4], m0, p0);
    }
    pPlanes->lNrExits = lNrExits;
    if (lNrExits == 0) {
        return;
    }
    int32 lExit = 0;
    do {
        const SRenderExit *pRenderExit = &pExit->m_Exit;
        TransferExitPlane(pPlanes->Exits[lExit][0], &pRenderExit->pl1, m0, p0);
        TransferExitPlane(pPlanes->Exits[lExit][1], &pRenderExit->pl3, m0, p0);
        TransferExitPlane(pPlanes->Exits[lExit][2], &pRenderExit->pl2, m0, p0);
        TransferExitPlane(pPlanes->Exits[lExit][3], &pRenderExit->pl4, m0, p0);
        pExit = pExit->m_pNext;
        lExit++;
    } while (lExit < lNrExits);
}

static float SphereMargin(const float *pPlane, const ZBoundElement *pBound)
{
    float fMargin = pBound->fRadius - pPlane[3];
    fMargin -= pPlane[0] * pBound->vCenter[0];
    fMargin -= pPlane[1] * pBound->vCenter[1];
    fMargin -= pPlane[2] * pBound->vCenter[2];
    return fMargin;
}

static float BoxMargin(const float *pPlane, const ZBoundElement *pBound, float fSphereMargin)
{
    float fMargin = fSphereMargin - pBound->fRadius;
    fMargin += ZAbs(pBound->vSize[0] * RowDot(&pBound->mMatrix[6], pPlane));
    fMargin += ZAbs(pBound->vSize[1] * RowDot(&pBound->mMatrix[3], pPlane));
    fMargin += ZAbs(pBound->vSize[2] * RowDot(&pBound->mMatrix[0], pPlane));
    return fMargin;
}

static bool SphereOutside(const float *pPlanes, int32 lNrPlanes, const ZBoundElement *pBound, float *pMargins)
{
    for (int32 i = 0; i < lNrPlanes; i++) {
        pMargins[i] = SphereMargin(&pPlanes[i * 4], pBound);
        if (IsNegative(pMargins[i])) {
            return true;
        }
    }
    return false;
}

static bool BoxOutside(const float *pPlanes, int32 lNrPlanes, const ZBoundElement *pBound, const float *pMargins)
{
    for (int32 i = 0; i < lNrPlanes; i++) {
        if (IsNegative(BoxMargin(&pPlanes[i * 4], pBound, pMargins[i]))) {
            return true;
        }
    }
    return false;
}

static uint32 CameraVisibility(const SViewPlanes *pPlanes, const ZBoundElement *pBound)
{
    float Margins[CAMERA_PLANE_COUNT];
    if (SphereOutside(pPlanes->Camera[0], CAMERA_PLANE_COUNT, pBound, Margins)) {
        return VOLUME_SPHERE_OUTSIDE | VOLUME_HIDDEN;
    }
    if (BoxOutside(pPlanes->Camera[0], CAMERA_PLANE_COUNT, pBound, Margins)) {
        return VOLUME_HIDDEN;
    }
    return VOLUME_VISIBLE;
}

static uint32 ExitVisibility(const SViewPlanes *pPlanes, const ZBoundElement *pBound, uint32 lCameraVisibility)
{
    if (lCameraVisibility & VOLUME_SPHERE_OUTSIDE) {
        return lCameraVisibility;
    }
    uint32 lExitVisibility = VOLUME_SPHERE_OUTSIDE | VOLUME_HIDDEN;
    int32 lExit = 0;
    do {
        const float *pExitPlanes = pPlanes->Exits[lExit][0];
        float Margins[EXIT_PLANE_COUNT];
        if (!SphereOutside(pExitPlanes, EXIT_PLANE_COUNT, pBound, Margins)) {
            if (lCameraVisibility & VOLUME_HIDDEN) {
                return lCameraVisibility;
            }
            if (!BoxOutside(pExitPlanes, EXIT_PLANE_COUNT, pBound, Margins)) {
                return lCameraVisibility;
            }
            lExitVisibility = VOLUME_HIDDEN;
        }
        lExit++;
    } while (lExit < pPlanes->lNrExits);
    return lCameraVisibility | lExitVisibility;
}

static uint32 VolumeVisibility(const SViewPlanes *pPlanes, const ZBoundElement *pBound)
{
    uint32 lVisibility = CameraVisibility(pPlanes, pBound);
    if (pPlanes->lNrExits == 0) {
        return lVisibility;
    }
    return ExitVisibility(pPlanes, pBound, lVisibility);
}

static void SpeedCheck(uint32 *pResults, const SViewPlanes *pPlanes, const ZBoundElement *pBounds, int32 lNrBounds)
{
    for (int32 lFirst = 0; lFirst < lNrBounds; lFirst += VOLUMES_PER_RESULT_WORD) {
        uint64 llWord = 0;
        for (int32 lSlot = 0; lSlot < VOLUMES_PER_RESULT_WORD && lFirst + lSlot < lNrBounds; lSlot++) {
            uint64 llVisibility = VolumeVisibility(pPlanes, &pBounds[lFirst + lSlot]);
            llWord |= llVisibility << (lSlot * 2);
        }
        pResults[0] = static_cast<uint32>(llWord);
        pResults[1] = static_cast<uint32>(llWord >> 32);
        pResults += 2;
    }
}

void doSpeedCheck(void *pBVols, int32 iNumBVols, const void *pCamPlanes, ZExitViewEntry *pExits, int iNExits, void *pResults,
    float *m0, float *p0, const char *)
{
    if (iNExits > MAX_TRANSFERRED_EXITS) {
        iNExits = MAX_TRANSFERRED_EXITS;
    }
    SViewPlanes Planes;
    TransferCamAndExits(&Planes, static_cast<const float *>(pCamPlanes), pExits, iNExits, m0, p0);
    SpeedCheck(static_cast<uint32 *>(pResults), &Planes, static_cast<const ZBoundElement *>(pBVols), iNumBVols);
}
