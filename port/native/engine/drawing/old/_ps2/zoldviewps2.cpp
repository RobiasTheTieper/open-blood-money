#include "engine/drawing/old/zoldviewbase.h"
#include "engine/drawing/old/_ps2/zolddrawps2.h"
#include "engine/drawing/old/_ps2/zoldviewps2.h"
#include "engine/system/_ps2/dot.h"
#include "engine/zstdlib/zmath.h"
#include "engine/drawing/old/zoldviewentry.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zstdlib/zcameraspace.h"
#include "openblood/crt.h"

static float OffsetDot(float fOffset, const float *pVector, const float *pColumn)
{
    float fSum = 0.0f;
    fSum += fOffset;
    fSum += pVector[0] * pColumn[0];
    fSum += pVector[1] * pColumn[1];
    fSum += pVector[2] * pColumn[2];
    return fSum;
}

static void TransformPoint(float *pOut, const float *pPoint, const float *pMatrix, const float *pOffset)
{
    for (int32 j = 0; j < 3; j++) {
        float Column[3] = { pMatrix[6 + j], pMatrix[3 + j], pMatrix[j] };
        pOut[j] = OffsetDot(pOffset[j], pPoint, Column);
    }
}

bool ClipRenderExit(SRenderExit *pView, const float *pCorners, const SRenderExit &exit)
{
    const Vec3 planes[] = { exit.pl1, exit.pl2, exit.pl3, exit.pl4 };
    unsigned outside[4] = {};
    for (int plane = 0; plane < 4; plane++) {
        for (int corner = 0; corner < 4; corner++) {
            if (!__builtin_signbit(ZDot(pCorners + 3 * corner, &planes[plane].x)))
                outside[corner] |= 1u << plane;
        }
        if (outside[0] & outside[1] & outside[2] & outside[3])
            return false;
    }

    Vec3 *edges[] = { &pView->pl1, &pView->pl2, &pView->pl3, &pView->pl4 };
    for (int edge = 0; edge < 4; edge++) {
        int next = (edge + 1) % 4;
        unsigned common = outside[edge] & outside[next];
        if (common) {
            int plane = 3;
            while (!(common & (1u << plane)))
                plane--;
            *edges[edge] = planes[plane];
        } else {
            vcross(&edges[edge]->x, pCorners + 3 * edge, pCorners + 3 * next);
            vnorm(&edges[edge]->x);
        }
    }
    return true;
}

bool TransformRenderExit(const float *pFarCorners, float *pPlane, float *pCorners, const float *m0, const float *p0, const ZROOM::ZExit *pExit)
{
    V3 edge1, edge2, normal, first;
    vsub(edge1, pExit->p2, pExit->p1);
    vsub(edge2, pExit->p3, pExit->p1);
    vcross(normal, edge1, edge2);
    vmmul(normal, m0);
    vmmul(first, pExit->p1, m0);
    vadd(first, p0);
    float offset = 0.0f - first[0] * normal[0] - first[1] * normal[1] - first[2] * normal[2];
    if (offset <= 0.0f)
        return false;
    int corner = 0;
    while (corner < 4 && !__builtin_signbit(OffsetDot(offset, pFarCorners + corner * 3, normal)))
        corner++;
    if (corner == 4)
        return false;

    v3copy(pCorners, first);
    const float *points[] = { pExit->p2, pExit->p3, pExit->p4 };
    for (int i = 0; i < 3; i++) {
        float *out = pCorners + 3 * (i + 1);
        vmmul(out, points[i], m0);
        vadd(out, p0);
    }
    v3copy(pPlane, normal);
    pPlane[3] = offset;
    return true;
}

void ZOldViewBase::CreateBoundElement(ZBoundElement *pBoundElement, ZBaseGeom *pBaseGeom, ZMatrix *pRoomToRoot)
{
    float Matrix[9];
    float Position[3];
    memcpy(Matrix, pBaseGeom->m_mMat, sizeof(Matrix));
    memcpy(Position, pBaseGeom->m_vPos, sizeof(Position));
    const ZBaseGeom *pGeom = pBaseGeom;
    while (!(pGeom->m_lControl & BASEGEOM_Dynamic)) {
        pGeom = pGeom->m_pParent;
        float ParentMatrix[9];
        float ParentPosition[3];
        vmmul(&ParentMatrix[0], &Matrix[0], pGeom->m_mMat);
        vmmul(&ParentMatrix[3], &Matrix[3], pGeom->m_mMat);
        vmmul(&ParentMatrix[6], &Matrix[6], pGeom->m_mMat);
        TransformPoint(ParentPosition, Position, pGeom->m_mMat, pGeom->m_vPos);
        memcpy(Matrix, ParentMatrix, sizeof(Matrix));
        memcpy(Position, ParentPosition, sizeof(Position));
    }
    const float *pRoomMatrix = pRoomToRoot->m0[0];
    float Offset[3];
    for (int32 j = 0; j < 3; j++) {
        Offset[j] = Position[j] - pRoomToRoot->p0[j];
    }
    float RoomPosition[3];
    vmtmul(&pBoundElement->mMatrix[0], &Matrix[0], pRoomMatrix);
    vmtmul(&pBoundElement->mMatrix[3], &Matrix[3], pRoomMatrix);
    vmtmul(&pBoundElement->mMatrix[6], &Matrix[6], pRoomMatrix);
    vmtmul(RoomPosition, Offset, pRoomMatrix);
    TransformPoint(pBoundElement->vCenter, pBaseGeom->m_vCen, pBoundElement->mMatrix, RoomPosition);
    pBoundElement->fRadius = pBaseGeom->m_fRadius;
    memcpy(pBoundElement->vSize, pBaseGeom->m_vSize, sizeof(pBoundElement->vSize));
}
