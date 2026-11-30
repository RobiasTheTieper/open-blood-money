// The cloth's port behaviour, kept out of the game source (port/overrides.json,
// docs/development/port/overrides.md):
// - ZCloth::DrawIt steps the cloth in fixed 1/40 s steps from an accumulator;
//   above 30 frames a second a cloth drawn twice in a frame takes the frame's
//   time once (docs/guide/frame-rate.md);
// - with the launcher's PC physics it steps the cloth as the PC version does
//   (docs/guide/enhancements.md).
#include "engine/system/_ps2/addscaled.h"
#include "engine/system/debugbreak.h"
#include "engine/fysix/cloth.h"
#include "engine/system/scratchpad.h"
#include "engine/zstdlib/reftab.h"
#include "openblood/refcast.h"
#include "engine/geomsbase/zgroup.h"
#include "engine/enginedata/geombuffer.h"
#include "engine/globals/globals.h"
#include "engine/enginedata/gamedata.h"
#include "engine/geomsextend/zplayer.h"
#include "engine/collision/old/zcollisionbaseold.h"
#include "engine/fysix/fysix_vector.h"
#include "engine/drawing/renderbase.h"
#include "engine/drawing/renderdrawbase.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/zstdlib/zmath.h"
#include "engine/system/abs.h"
#include "engine/system/sqrt.h"
#include "engine/system/_ps2/dot.h"
#include "engine/fysix/fysix_geometry.h"
#include "engine/system/minmaxoperator.h"
#include "openblood/crt.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/fysix/_sdl/physicsportsdl.h"
#include "engine/system/_sdl/frameratesdl.h"

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

extern "C" void Cloth_UpdatePrims(float *pPositions, uint16 *pTriangles, uint32 lNrTriangles, uint32 lNrParticles, uint16 *pCopyList, uint32 lCopyListLen);

namespace {
// The PC version's cloth step and accumulator cap (0x762c14, 0x76340c) and its
// obstacle radius (0x41f00000).
const float PC_CLOTH_STEP = 0.02f;
const float PC_CLOTH_MAX_SYNC = 0.099999994f;
const float PC_CLOTH_OBSTACLE_RADIUS = 30.0f;

// Copy of the portable SolveConstraint in src/engine/fysix/cloth.cpp, a file-level
// function there: one distance constraint, as the PS2's inline VU0 code solves it.
void SolveConstraint(const ClothConstraint *pConstraint, float *pPositions, float fElasticity)
{
    float *a = &pPositions[pConstraint->ix1 * 3];
    float *b = &pPositions[pConstraint->ix2 * 3];
    V3 vDelta;
    vsub(vDelta, b, a);
    float fRatio = pConstraint->m_fDoubleSquare / (vdot(vDelta, vDelta) + pConstraint->m_fSquare);
    float fWeightA = pConstraint->m_fWeightedInvMassSum * fElasticity;
    float fWeightB = 0.0f - fElasticity + pConstraint->m_fWeightedInvMassSum * fElasticity;
    fWeightA = fWeightA - fWeightA * fRatio;
    fWeightB = fWeightB - fWeightB * fRatio;
    for (int i = 0; i < 3; i++) {
        a[i] = a[i] + vDelta[i] * fWeightA;
    }
    for (int i = 0; i < 3; i++) {
        b[i] = b[i] + vDelta[i] * fWeightB;
    }
}
} // namespace

// Port copy of ZCloth::DrawIt (src/engine/fysix/cloth.cpp, 0x0025a254).
void ZCloth::DrawIt(const float *m0, const float *p0)
{
    if (!m_lNrParticles)
        return;
    if (g_pSysInterface->DeltaFrameTime <= 0.0f)
        return;
    bool simulate = true;
    if (m_pCurClothPositionPtr) {
        if (ZAbs(static_cast<float>(g_pSysInterface->FrameTime - m_pCurClothPositionPtr->LastUsedTime)) < 0.000001f)
            simulate = false;
    }
    // Port: PC physics steps the cloth as the PC (0x580930): 1/50 s steps with
    // the accumulator capped at 0.1 s, where the PS2 takes 1/40 s steps and caps
    // it at 0.125 s.
    const bool bPcPhysics = Settings().bPcPhysics;
    const float fStep = bPcPhysics ? PC_CLOTH_STEP : 1.0f / 40.0f;
    const float fMaxSync = bPcPhysics ? PC_CLOTH_MAX_SYNC : 0.12499999f;
    if (simulate) {
        m_fSyncTimeStep += g_pSysInterface->DeltaFrameTime;
        // Port: a cloth drawn twice in a frame (a character's coat in the main
        // view and in a shadow or mirror view) must take the frame's time once.
        // The test above skips the second call only when the first one stepped
        // and marked the buffer with this frame's time, which at 30 frames a
        // second is every frame; above 40 most frames take no step, and the
        // cloth gathered the frame's time once per call: 66 steps a second
        // instead of 40 in M01 at 144 frames a second. Above 30 frames a second
        // the buffer is marked whenever the frame's time is taken.
        if (!PS2FrameRate() && m_pCurClothPositionPtr)
            m_pCurClothPositionPtr->LastUsedTime = g_pSysInterface->FrameTime;
        if (m_fSyncTimeStep > fMaxSync)
            m_fSyncTimeStep = fMaxSync;
        while (m_fSyncTimeStep >= fStep) {
            m_fSyncTimeStep -= fStep;
            const unsigned long long lTraceStart = PhysicsTraceBegin();
            V3 gravityVect = { 0.0f, -1.0f, 0.0f };
            uint32 i;
            uint32 j;
            vmtmul(gravityVect, m0);
            if (g_pSysInterface->WindowFirst->GetInCutSequence()) {
                ZPlayer *pHero = static_cast<ZPlayer *>(ZGEOM::RefToPtr(m_rHero));
                if (pHero && (pHero->m_CurrentStatus & PLAYER_STATUS_Dead)) {
                    zmath::vset(gravityVect, 0.0f, -1.0f, 0.0f);
                    GetLocalVect(gravityVect);
                }
            }
            if (!m_pCurClothPositionPtr) {
                if (g_pSysInterface->PreFrameTime >= m_pGroupActiveTime[0]) {
                    for (uint32 i = 0; i < m_iMaxNrVisible; i++) {
                        if (m_ppPositions[i].m_pOwner && g_pSysInterface->PreFrameTime > m_ppPositions[i].LastUsedTime) {
                            m_ppPositions[i].m_pOwner->m_pCurClothPositionPtr = 0;
                            m_ppPositions[i].m_pOwner = 0;
                            BaseGeom()->SetPrim(m_iOrgPrim);
                        }
                    }
                    m_pGroupActiveTime[0] = g_pSysInterface->FrameTime;
                }
                for (uint32 i = 0; i < m_iMaxNrVisible; i++) {
                    if (!m_ppPositions[i].m_pOwner) {
                        m_pCurClothPositionPtr = &m_ppPositions[i];
                        m_ppPositions[i].m_pOwner = this;
                        m_ppPositions[i].LastUsedTime = g_pSysInterface->FrameTime;
                        PrepareCloth(i, gravityVect);
                        BaseGeom()->m_lControl = (BaseGeom()->m_lControl & ~BASEGEOM_LightDirty) | BASEGEOM_LightDirty;
                        BaseGeom()->SetPrim(m_pCurClothPositionPtr->m_Prim);
                        return;
                    }
                }
            }
            if (!m_pCurClothPositionPtr)
                return;
            M33 tm0;
            V3 tp0;
            V3 sz;
            V3 movement;
            float l2;
            endian_float *pPositions;
            m_pCurClothPositionPtr->LastUsedTime = g_pSysInterface->FrameTime;
            mreset(tm0);
            vcopy(tp0, m_pBaseGeom->Cen());
            vmmul(tp0, m0);
            vadd(tp0, p0);
            sz[2] = sz[1] = sz[0] = m_pBaseGeom->Radius();
            if (m_OldPosition[0] == 0.0f && m_OldPosition[1] == 0.0f && m_OldPosition[2] == 0.0f)
                vcopy(m_OldPosition, tp0);
            vsub(movement, tp0, m_OldPosition);
            vcopy(m_OldPosition, tp0);
            vmtmul(movement, m0);
            l2 = vlen2(movement);
            if (l2 > 10000.0f) {
                if (!IsGeomType<ZTie>(this)) {
                    endian_float *pPositions = m_pCurClothPositionPtr->m_pPositions;
                    for (i = 0; i < m_lNrParticles; i++) {
                        vcopy(pPositions + i * 3, m_pParticles + i * 3);
                        vcopy(pPositions + (i + m_lNrParticles) * 3, m_pParticles + i * 3);
                    }
                }
                vreset(movement);
            } else if (l2 > 225.0f) {
                vscalar(movement, 1.0f / ZSqrt(l2));
            } else {
                vscalar(movement, 1.0f / 15.0f);
            }
            if (m_iUseWind == MOVEMENTBASED)
                vscalar(m_WindSpeed, movement, 0.125f);
            pPositions = m_pCurClothPositionPtr->m_pPositions;
            // Port: the PC passes its 1/50 s step (0.02) to both.
            if (m_iUseWind != MOVEMENTBASED)
                ApplyGravity(pPositions, gravityVect, movement, bPcPhysics ? PC_CLOTH_STEP : 0.025f);
            else
                ApplyGravity(pPositions, gravityVect, 0, bPcPhysics ? PC_CLOTH_STEP : 0.025f);
            ApplyWind(pPositions, bPcPhysics ? PC_CLOTH_STEP : 0.025f);
            ZBaseGeom *list[4];
            uint32 lNrDynamicGeoms = 0;
            // Port: the PC looks for the obstacles after the iterations.
            if (m_iActorCollision == ALL && !bPcPhysics)
                lNrDynamicGeoms = ZCollisionBase::s_pCollisionBase->GetGeomsInBox(
                    list, list + 4, GT_StdObjs, tm0, tp0, sz, COLIMASK_Background, false, true, true);
            for (j = 0; j < m_iIterations; j++) {
                ClothConstraint *pCur3 = m_pConstraints;
                endian_float *myPos;
                endian_float *myPars;
                int32 *zeroTest;
                for (i = 0; i < m_lNrConstraints; i++, pCur3++) {
                    SolveConstraint(pCur3, pPositions, m_fElasticity);
                }
                HandleTensions(pPositions);
                myPos = pPositions;
                myPars = m_pParticles;
                zeroTest = reinterpret_cast<int32 *>(m_pParticlesInvMass);
                for (i = 0; i < m_lNrParticles; i++) {
                    if (*zeroTest == 0) {
                        myPos[0] = myPars[0];
                        myPos[1] = myPars[1];
                        myPos[2] = myPars[2];
                    }
                    zeroTest++;
                    myPos += 3;
                    myPars += 3;
                }
                // Port: the PC handles the obstacles once per step, after the
                // iterations, with or without wind.
                if (m_iUseWind != NO && !bPcPhysics) {
                    switch (m_iActorCollision) {
                    case NONE:
                        break;
                    case HERO:
                        HandleObstacle(m_pHero, 30.0f);
                        break;
                    case ALL:
                        for (i = 0; i < lNrDynamicGeoms; i++) {
                            if (IsGeomType<ZSTDOBJ>(list[i]))
                                HandleObstacle(list[i]->GetGeom(), 35.0f);
                        }
                        break;
                    }
                }
            }
            if (bPcPhysics) {
                // Port: the PC version's obstacles (0x580930): radius 30 for the
                // hero and for every dynamic ZSTDOBJ, where the PS2 uses 35 for
                // the dynamic ones.
                switch (m_iActorCollision) {
                case NONE:
                    break;
                case HERO:
                    HandleObstacle(m_pHero, PC_CLOTH_OBSTACLE_RADIUS);
                    break;
                case ALL:
                    lNrDynamicGeoms = ZCollisionBase::s_pCollisionBase->GetGeomsInBox(
                        list, list + 4, GT_StdObjs, tm0, tp0, sz, COLIMASK_Background, false, true, true);
                    for (i = 0; i < lNrDynamicGeoms; i++) {
                        if (IsGeomType<ZSTDOBJ>(list[i]))
                            HandleObstacle(list[i]->GetGeom(), PC_CLOTH_OBSTACLE_RADIUS);
                    }
                    break;
                }
            } else if (m_iUseWind == NO) {
                switch (m_iActorCollision) {
                case NONE:
                    break;
                case HERO:
                    HandleObstacle(m_pHero, 30.0f);
                    break;
                case ALL:
                    for (i = 0; i < lNrDynamicGeoms; i++) {
                        if (IsGeomType<ZSTDOBJ>(list[i]))
                            HandleObstacle(list[i]->GetGeom(), 35.0f);
                    }
                    break;
                }
            }
            CollidePlanes();
            for (uint32 k = 0; k < m_lCopyListLen;) {
                uint32 s = m_pCopyList[k++] * 3;
                uint32 d = m_pCopyList[k++] * 3;
                vcopy(pPositions + d, pPositions + s);
            }
            PhysicsTraceEnd(PHYSICS_TRACE_CLOTH, lTraceStart);
        }
    }
    if (!m_pCurClothPositionPtr)
        return;
    endian_float *pPositions = m_pCurClothPositionPtr->m_pPositions;
    Cloth_UpdatePrims(pPositions, m_pTriangles, m_lNrTriangles,
        m_lNrParticles, m_pCopyList, m_lCopyListLen);
    uint32 lCurPrim = m_pCurClothPositionPtr->m_Prim;
    const unsigned char *lNormals = SPR_CLOTH_NORMALS;
    for (uint32 i = 0; i < m_lNrClothPrims; i++) {
        g_pRenderDll->m_pPrimControl->SetPrimExtraData(
            lCurPrim, PRIMDATA_VERTICES, &m_pCurClothPositionPtr->m_pPositions[m_pPrimIndex[i * 2]],
            m_pPrimIndex[i * 2 + 1]);
        g_pRenderDll->m_pPrimControl->SetPrimExtraData(
            lCurPrim, PRIMDATA_NORMALS, reinterpret_cast<const void *>(lNormals + m_pPrimIndex[i * 2] * 4),
            m_pPrimIndex[i * 2 + 1]);
        lCurPrim = g_pRenderDll->m_pPrimControl->GetSubPrim(lCurPrim, 1);
    }
    BaseGeom()->m_lControl = (BaseGeom()->m_lControl & ~BASEGEOM_LightDirty) | BASEGEOM_LightDirty;
}
