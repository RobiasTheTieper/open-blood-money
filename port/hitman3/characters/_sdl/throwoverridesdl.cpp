// 47's throw's port behaviour, kept out of the game source
// (port/overrides.json, docs/development/port/overrides.md): the modern layout's LT
// winds a throw up and calls it off when let go first (SModernPadSDL, sysinputsdl.h).
#include "hitman3/characters/zhitman3actions.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/hm3items.h"
#include "hitman3/camera/hm3camera.h"
#include "engine/animation/animation.h"
#include "engine/zstdlib/zmath.h"
#include "engine/globals/globals.h"
#include "engine/system/_sdl/inputportsdl.h"
#include <SDL3/SDL.h>

// Port copy of 0x00334fe0: ZHitmanActionThrowItem::Update (1496 bytes) (src/hitman3/characters/zhitman3actions.cpp)
bool ZHitmanActionThrowItem::Update()
{
    // Port: LT let go of the wind-up calls the throw off; 47 keeps the item. Until
    // the layout lets go of triangle a new wind-up ends the same way.
    if (!IsThrowing() && InputModernThrowCancelled()) {
        if (SDL_getenv("OPENBLOOD_TRACE_MODERN"))
            SDL_Log("modern throw: called off");
        return false;
    }
    if (g_pSysInterface->FrameTime < m_fTimeThrowStart) {
        return true;
    }
    if (!IsThrowing()) {
        if (m_pHitman->ActionThrowItem() || g_pSysInterface->FrameTime == m_fTimeThrowStart) {
            if (m_pHitman->IsOnMovementGuide()) {
                return false;
            }
            float fPercent = static_cast<float>(g_pSysInterface->FrameTime - m_fTimeThrowStart) / (static_cast<float>(m_iNrFrames) * 0.04f);
            m_fAnimPrc = fPercent < 8191.0f / 8192.0f ? fPercent : 8191.0f / 8192.0f;
            m_fForce = fPercent < 8191.0f / 8192.0f ? fPercent : 8191.0f / 8192.0f;
            m_pHitman->SetBoneFrameBlend(m_pAnimThrowTighten, fPercent < 8191.0f / 8192.0f ? fPercent : 8191.0f / 8192.0f, 0.0f, false, 0);
            return true;
        }
    }
    if (!IsThrowing()) {
        if (SDL_getenv("OPENBLOOD_TRACE_MODERN"))
            SDL_Log("modern throw: release after %.2f s", static_cast<float>(g_pSysInterface->FrameTime - m_fTimeThrowStart));
        V3 v0;
        m_fTimeThrow = g_pSysInterface->FrameTime;
        m_fAnimPrc = 0.0f;
        m_bThrowing = true;
        zmath::vset(v0, 0.0f, 0.0f, 1.0f);
        m_pHitman->m_pCameraControl->GetBaseGeom()->GetRootVect(v0);
        if (m_pAnimThrowDown && v0[1] < -0.2f) {
            m_pAnim = m_pAnimThrowDown;
        } else {
            m_pAnim = m_pAnimThrow;
        }
        if (m_bLeftHandThrow) {
            m_pHitman->AttachLHandItem(0);
            m_pHitman->ForceRHandItem(m_pItem, true);
        }
        int32 iMetakeyIndex = 0;
        int32 iStartFrame = GetMetaKeyFrameNr(MetaKey::START, m_pAnim, 0);
        int32 iFrame1 = GetMetaKeyFrameNr(MetaKey::CONTACT, m_pAnim, &iMetakeyIndex) - iStartFrame;
        int32 iFrame2 = GetMetaKeyFrameNr(MetaKey::CONTACT, m_pAnim, &iMetakeyIndex) - iStartFrame;
        if (iFrame2 < 0) {
            iFrame2 = iFrame1;
            iFrame1 -= 3;
            if (iFrame1 < 0) {
                iFrame1 = 0;
            }
        }
        m_iNrFrames = m_pAnim->m_Frames - 1;
        m_fThrowReleasePrc = static_cast<float>(iFrame2) / static_cast<float>(m_iNrFrames);
        m_fThrowReleaseCheckPrc = static_cast<float>(iFrame1) / static_cast<float>(m_iNrFrames);
        bool bUpperBody = m_pAnim->IsUpperBody();
        m_pHitman->StartAnimSound(m_pAnim->m_SoundIndex, !bUpperBody, 0, 0.0f, false, 0);
        if (m_pHitman->IsInElevator()) {
            if (CheckForColiInElevator()) {
                m_pHitman->SlipRightHandItem(false);
                m_bItemSlippedInElevator = true;
            }
        }
    }
    const float fPercent = static_cast<float>(g_pSysInterface->FrameTime - m_fTimeThrow) / (static_cast<float>(m_iNrFrames) * 0.04f);
    const float fForceAdjust = g_pSysInterface->DeltaFrameTime * 30.0f + 0.125f;
    const float fForceMul = m_pItem->GetItemTemplate()->GetItemSize() == ITEMSIZE_LARGE ? 4.5f : 6.5f;
    const float fThrowStrength = m_fForce * fForceMul * fForceAdjust;
    if (m_fThrowReleaseCheckPrc <= fPercent && !m_bThrowCheckedForColi && !m_bItemSlippedInElevator) {
        m_bThrowCheckedForColi = true;
        if (CheckForColi()) {
            ReleaseItem(fThrowStrength);
        }
    }
    if (m_fThrowReleasePrc <= fPercent && !m_bThrown && !m_bItemSlippedInElevator) {
        ReleaseItem(fThrowStrength);
    }
    m_pHitman->SetBoneFrameBlend(m_pAnim, fPercent < 1.0f ? fPercent : 1.0f, 0.0f, false, 0);
    m_pHitman->GetIKBoneMat(m_pHitman->RHandBoneIndex(), m_LastItemRot);
    if (fPercent <= 1.0f) {
        return true;
    }
    return false;
}
