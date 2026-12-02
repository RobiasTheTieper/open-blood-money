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

// 0x0033a2f4: ZHitmanActionStrangulate::Update (1612 bytes)
bool ZHitmanActionStrangulate::Update() {
    m_pHitman->m_bTighteningFiberWire = false;
    if (m_eState == eTighten) {
        m_pHitman->m_bTighteningFiberWire = true;
        if (m_pHitman->IsOnMovementGuide()) {
            m_eState = eMiss;
            return false;
        }
        if (m_pHitman->IsFiringWeapon() && !BuiltinModOption("openblood.reprisal_weapons", "simple_wire")) {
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
            m_pTarget = static_cast<ZHM3Actor *>(ZGEOM::RefToPtr(m_pHitman->m_rNearestFrontEnemy));
            m_ttAttackStart = g_pSysInterface->FrameTime;
            bool bOkFromCallback = true;
            if (GetHM3GameData()->GetLevelControl()) {
                bOkFromCallback = GetHM3GameData()->GetLevelControl()->CanHitmanFiberWireTarget(m_pTarget);
            }
            if (m_pTarget && TargetInFront() && m_pTarget->m_eActorSpecies == eHuman && !m_pTarget->IsSleeping() && !m_pTarget->GetNearDeath() && !m_pTarget->IsUnconscious() && bOkFromCallback) {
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
