#include "hitman3/characters/zhitman3actions.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/zhitman3movement.h"
#include "hitman3/characters/hm3actor.h"
#include "hitman3/characters/hm3items.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/animation/animation.h"
#include "engine/zstdlib/zmath.h"
#include "engine/globals/globals.h"
#include "engine/mods/_sdl/modmanager.h"
#include "hitman3/camera/hm3camera.h"
#include "engine/collision/old/zcollisionbaseold.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/eventsbase/coli.h"
#include "engine/geomsbase/zgroup.h"
#include "engine/geomsbase/zroom.h"
#include "engine/fysix/fysix_vector.h"
#include "engine/system/abs.h"
#include "engine/system/_ps2/dot.h"
#include "openblood/crt.h"
#include "hitman3/hitman3/_sdl/reprisaloptionssdl.h"

// SIMPLIFIED STRANGLE (openblood.reprisal_weapons simple_wire), as in Reprisal:
// the wire still tightens while fire is held, but takes whoever stands in a wide
// box around 47 (StrangleBoxWidth 140 to each side, 60 up and down, and from
// StrangleMaxDistance 40 plus StrangleBackwardsOffset 140 along his facing,
// where the game's own box is 30 by 80), seen, with 47 behind them, and
// whichever of them lies nearest the way the camera looks.
static const float STRANGLE_RANGE[3] = { 140.0f, 60.0f, 180.0f };
static const float STRANGLE_OFFSET[3] = { 0.0f, 0.0f, 10.0f - 40.0f };
// 47 within the target's rear 120 degrees (StrangleSectorAngle), and the target
// within 90 degrees (StrangleMaxFacingDelta) of the camera's heading; the game
// asks for 45 degrees of 47's own.
static const float STRANGLE_REAR_ANGLE = 120.0f;
static const float STRANGLE_FACING = 90.0f;

static bool SimpleWire()
{
    return BuiltinModOption("openblood.reprisal_weapons", "simple_wire");
}

// Whether the wire may take the target, and how far (in degrees) it lies from
// the camera's heading.
static bool SimpleWireAllowed(ZHitman3 *pHitman, ZHM3Actor *pTarget, float *pfFacing)
{
    ZHM3LevelControl *pLevelControl = GetHM3GameData()->GetLevelControl();
    if (pLevelControl && !pLevelControl->OnHitmanMayStrangulateTarget(pTarget))
        return false;
    if (ZAbs(pTarget->GetAngleToObject(pHitman->GetRef())) < STRANGLE_REAR_ANGLE)
        return false;
    V3 vHitman;
    V3 vTarget;
    M33 m0;
    pHitman->GetRootTM(m0, vHitman);
    pTarget->GetRootTM(m0, vTarget);
    vsub(vTarget, vHitman);
    vTarget[1] = 0.0f;
    V3 vView = { 0.0f, 0.0f, 1.0f };
    pHitman->m_pCameraControl->GetBaseGeom()->GetRootVect(vView);
    vView[1] = 0.0f;
    if (vlen(vTarget) < 0.001f || vlen(vView) < 0.001f)
        return false;
    vnorm(vTarget);
    vnorm(vView);
    const float fFacing = RadToDeg(safe_acos(ZDot(vTarget, vView)));
    if (pfFacing)
        *pfFacing = fFacing;
    return fFacing <= STRANGLE_FACING;
}

// The person the simplified strangle takes, as ZPlayer::GetNearestEnemy finds
// the game's front enemy but in the wider box, choosing by the camera's heading.
static ZHM3Actor *SimpleWireTarget(ZHitman3 *pHitman)
{
    M33 m0;
    V3 p0;
    V3 v1;
    pHitman->GetRootCenter(m0, p0);
    vmmul(v1, STRANGLE_OFFSET, m0);
    vadd(p0, p0, v1);
    static ZBaseGeom *s_apGroups[2048];
    const uint32 lNrGroups = ZCollisionBase::s_pCollisionBase->GetGeomsInBox(s_apGroups, s_apGroups + 2048, GT_Groups, m0, p0,
        STRANGLE_RANGE, COLIMASK_Background, false, true, true);
    ZHM3Actor *pBest = 0;
    float fBest = 1e30f;
    for (uint32 a = 0; a != lNrGroups; a++) {
        for (ZBaseGeom *pZGeom = static_cast<ZGROUP *>(s_apGroups[a]->m_pExtraGeom)->m_pGroupFirst; pZGeom; pZGeom = pZGeom->Next()) {
            if (!pZGeom->m_pExtraGeom || !stristr(pZGeom->m_pExtraGeom->Name(), "ground"))
                continue;
            ZGEOM *pEnemy = pZGeom->m_pExtraGeom;
            if (!IsGeomType<ZHM3Actor>(pEnemy) || !static_cast<ZActor *>(pEnemy)->GetActorState() || !pHitman->IsValidEnemy(pEnemy))
                continue;
            V3 p1;
            pEnemy->GetCen(p1);
            p1[1] += 25.0f;
            pEnemy->GetRootPoint(p1);
            V3 vOffset;
            vsub(vOffset, p1, p0);
            vmmul(vOffset, m0);
            if (ZAbs(vOffset[0]) > STRANGLE_RANGE[0] || ZAbs(vOffset[1]) > STRANGLE_RANGE[1] || ZAbs(vOffset[2]) > STRANGLE_RANGE[2])
                continue;
            float fFacing = 0.0f;
            ZHM3Actor *pActor = static_cast<ZHM3Actor *>(pEnemy);
            if (!SimpleWireAllowed(pHitman, pActor, &fFacing) || fFacing >= fBest)
                continue;
            // Seen head to head, as the game's front enemy must be.
            M33 mHead;
            V3 vHead0;
            V3 vHead1;
            pHitman->GetBoneMatPos(mHead, vHead0, HEAD);
            pHitman->GetRootPoint(vHead0);
            pActor->GetBoneMatPos(mHead, vHead1, HEAD);
            pActor->GetRootPoint(vHead1);
            vHead0[1] += 20.0f;
            vHead1[1] += 20.0f;
            COLI coli;
            coli.m_bBothSides = true;
            v3copy(coli.lp, vHead0);
            vsub(coli.ln, vHead1, vHead0);
            if (g_pEngineData->m_pRoot->ChkLineColi(&coli, GT_StdObjs, COLIMASK_Background | COLIMASK_Sight, -1, true, false))
                continue;
            pBest = pActor;
            fBest = fFacing;
        }
    }
    return pBest;
}

// 0x0033a2f4: ZHitmanActionStrangulate::Update (1612 bytes)
bool ZHitmanActionStrangulate::Update()
{
    m_pHitman->m_bTighteningFiberWire = false;
    if (m_eState == eTighten) {
        m_pHitman->m_bTighteningFiberWire = true;
        if (m_pHitman->IsOnMovementGuide()) {
            m_eState = eMiss;
            return false;
        }
        if (m_pHitman->IsFiringWeapon()) {
            Header *pAnim = m_pAnimStrangulateTighten;
            if (m_pAnimStrangulateTightenCrouch && m_pHitman->IsCrouchingMode(true)) {
                pAnim = m_pAnimStrangulateTightenCrouch;
            }
            float fTimePrc = static_cast<float>(g_pSysInterface->FrameTime - m_ttTightenStart) / (m_iNumberFrames / 25.0f);
            fTimePrc = fTimePrc < 1.0f ? fTimePrc : 1.0f;
            m_pHitman->SetBoneFrameBlend(pAnim, fTimePrc, m_pAnimStrangulateTighten->m_BlendFrames * 0.04f, false, ANIMCON_Priority2);
            if (fTimePrc > 0.5f) {
                m_pHitman->m_ActionState.m_bStrangulating = true;
                m_pHitman->SetCurrentVictim(m_pTarget);
            }
            return true;
        } else {
            m_pHitman->UpdateLastAttackTime();
            // Port: SIMPLIFIED STRANGLE chooses and checks its target its own way.
            const bool bSimpleWire = SimpleWire();
            // REPRISAL HANDLING widens only the close-combat box, as in Reprisal; the
            // wire keeps the game's.
            const REF rFront = ReprisalHandling() ? PortNearestFrontEnemyGameBox(m_pHitman) : m_pHitman->m_rNearestFrontEnemy;
            m_pTarget = bSimpleWire ? SimpleWireTarget(m_pHitman) : static_cast<ZHM3Actor *>(ZGEOM::RefToPtr(rFront));
            m_ttAttackStart = g_pSysInterface->FrameTime;
            bool bOkFromCallback = true;
            if (GetHM3GameData()->GetLevelControl()) {
                bOkFromCallback = GetHM3GameData()->GetLevelControl()->CanHitmanFiberWireTarget(m_pTarget);
            }
            if (m_pTarget && (bSimpleWire ? SimpleWireAllowed(m_pHitman, m_pTarget, 0) : TargetInFront()) && m_pTarget->m_eActorSpecies == eHuman && !m_pTarget->IsSleeping() && !m_pTarget->GetNearDeath() && !m_pTarget->IsUnconscious() && bOkFromCallback) {
                bool bOnStairs = m_pHitman->IsOnStairs() || (IsGeomType<ZHM3Actor>(m_pTarget) && m_pTarget->IsOnStairs());
                bool bGeometryInFront = m_pHitman->CheckGeometryInFront(false);
                bGeometryInFront |= m_pHitman->CheckGeometryInFront(true);
                bool bTargetInChair = m_pTarget->IsSittingDown();
                m_pTarget->SetLeaveBloodTrail(false);
                if (bTargetInChair) {
                    m_eState = eChairStrangle;
                    ZHM3MovementKillTargetAnimLineup::EKillType eStrangleType;
                    Header *pAnim;
                    Header *pAnimTarget = 0;
                    V3 p0;
                    vreset(p0);
                    if (m_pTarget->m_eBodyPosition == ZHM3Actor::eSittingDownBar) {
                        m_eState = eSafeStrangle;
                        eStrangleType = ZHM3MovementKillTargetAnimLineup::eQuickRagdoll;
                        pAnim = m_pHitman->m_pAnimStrangleQuick;
                    } else {
                        eStrangleType = ZHM3MovementKillTargetAnimLineup::eChair;
                        pAnim = m_pHitman->m_pAnimGarrot_Chair;
                        zmath::vset(p0, 0.0f, 0.0f, -85.0f);
                        pAnimTarget = m_pTarget->GetAnimDieStrangleChair();
                    }
                    ZHM3MovementKillTargetAnimLineup *pStrangulateMovement = m_pHitman->GetMovementKillTargetLineup();
                    pStrangulateMovement->SetForce3rdPersonOnEnter(true);
                    REF rWeaponTemplate = m_pWeaponTemplate->GetRef();
                    if (eStrangleType == ZHM3MovementKillTargetAnimLineup::eChair) {
                        pStrangulateMovement->SetAlignPos(p0);
                    }
                    pStrangulateMovement->SetKillTarget(true);
                    pStrangulateMovement->ActivateMovement(pAnim, m_pTarget, rWeaponTemplate, pAnimTarget, eStrangleType);
                    m_pHitman->m_ActionState.m_bStrangulating = true;
                    m_pHitman->SetCurrentVictim(m_pTarget);
                    return false;
                } else if (bOnStairs || bGeometryInFront) {
                    m_eState = eSafeStrangle;
                    ZHM3MovementKillTargetAnimLineup::EKillType eStrangleType;
                    Header *pAnim;
                    if (UseHighStrangle()) {
                        eStrangleType = ZHM3MovementKillTargetAnimLineup::eQuickHigh;
                        pAnim = m_pHitman->m_pAnimStrangleQuickHigh;
                    } else {
                        eStrangleType = ZHM3MovementKillTargetAnimLineup::eQuickRagdoll;
                        pAnim = m_pHitman->m_pAnimStrangleQuick;
                    }
                    V3 p0;
                    zmath::vset(p0, 0.0f, 0.0f, -40.0f);
                    ZHM3MovementKillTargetAnimLineup *pStrangulateMovement = m_pHitman->GetMovementKillTargetLineup();
                    REF rWeaponTemplate = m_pWeaponTemplate->GetRef();
                    pStrangulateMovement->SetForce3rdPersonOnEnter(true);
                    pStrangulateMovement->SetAlignPos(p0);
                    pStrangulateMovement->SetKillTarget(true);
                    pStrangulateMovement->ActivateMovement(pAnim, m_pTarget, rWeaponTemplate, static_cast<Header *>(0), eStrangleType);
                    m_pHitman->m_ActionState.m_bStrangulating = true;
                    m_pHitman->SetCurrentVictim(m_pTarget);
                    return false;
                } else {
                    m_pAnimStrangulate = m_pHitman->GetAnimStrangle(&m_szAnimStrangleVictim, m_pTarget);
                    m_eState = eStrangulate;
                    V3 p0;
                    zmath::vset(p0, 0.0f, 0.0f, -50.0f);
                    ZHM3MovementKillTargetAnimLineup *pStrangulateMovement = m_pHitman->GetMovementKillTargetLineup();
                    REF rWeaponTemplate = m_pWeaponTemplate->GetRef();
                    pStrangulateMovement->SetForce3rdPersonOnEnter(true);
                    pStrangulateMovement->SetAlignPos(p0);
                    if (pStrangulateMovement->ActivateMovement(m_pAnimStrangulate, m_pTarget, rWeaponTemplate, m_szAnimStrangleVictim,
                            ZHM3MovementKillTargetAnimLineup::eNormal)) {
                        m_pHitman->m_ActionState.m_bStrangulating = true;
                        m_pHitman->SetCurrentVictim(m_pTarget);
                        return false;
                    } else {
                        m_eState = eSafeStrangle;
                        ZHM3MovementKillTargetAnimLineup::EKillType eStrangleType;
                        Header *pAnim;
                        if (UseHighStrangle()) {
                            eStrangleType = ZHM3MovementKillTargetAnimLineup::eQuickHigh;
                            pAnim = m_pHitman->m_pAnimStrangleQuickHigh;
                        } else {
                            eStrangleType = ZHM3MovementKillTargetAnimLineup::eQuickRagdoll;
                            pAnim = m_pHitman->m_pAnimStrangleQuick;
                        }
                        V3 p0;
                        zmath::vset(p0, 0.0f, 0.0f, -40.0f);
                        pStrangulateMovement->SetForce3rdPersonOnEnter(true);
                        pStrangulateMovement->SetAlignPos(p0);
                        pStrangulateMovement->SetKillTarget(true);
                        pStrangulateMovement->ActivateMovement(pAnim, m_pTarget, rWeaponTemplate, static_cast<Header *>(0), eStrangleType);
                        m_pHitman->m_ActionState.m_bStrangulating = true;
                        m_pHitman->SetCurrentVictim(m_pTarget);
                        return false;
                    }
                }
            } else {
                m_eState = eMiss;
                m_iNumberFrames = m_pAnimStrangulateMiss->m_Frames - 1;
            }
        }
    }
    return m_eState != eMiss;
}
