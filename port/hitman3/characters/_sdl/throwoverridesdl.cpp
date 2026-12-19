// 47's throw's port behaviour, kept out of the game source
// (port/overrides.json, docs/development/port/overrides.md): with the modern
// layout, Reprisal's throw mode (ZHitmanActionThrowItem::Update, 0x16ae454) winds
// the throw up while throw mode is on, throws when the throw state says so and
// otherwise calls it off by unwinding (SModernPadSDL, sysinputsdl.h).
#include "hitman3/characters/zhitman3actions.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/hm3items.h"
#include "hitman3/camera/hm3camera.h"
#include "engine/animation/animation.h"
#include "engine/zstdlib/zmath.h"
#include "engine/globals/globals.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "openblood/frameclock.h"
#include "openblood/framedelta.h"
#include <SDL3/SDL.h>

// Port copy of 0x00334fe0: ZHitmanActionThrowItem::Update (1496 bytes) (src/hitman3/characters/zhitman3actions.cpp)
bool ZHitmanActionThrowItem::Update()
{
    if (g_pSysInterface->FrameTime < m_fTimeThrowStart) {
        return true;
    }
    // Port: Reprisal's throw mode with the modern layout. Throw mode
    // (m_bThrowItem) winds up; once it is off the state throws (RT) or calls the
    // throw off (LT let go, D-down); a throw already under way is called off too
    // when 47's input stops or the state changes.
    const bool bModern = InputModernDrives();
    // ReleaseItem uses this impulse for ordinary rigid bodies. Knives
    // and hammers have their own targeted flight in ZKnifeThrower.
    const bool small = !m_bThrown && m_pItem->GetItemTemplate()->GetItemSize() != ITEMSIZE_LARGE;
    const bool bActive = m_pHitman->m_bActive;
    const int32 lState = InputModernThrowState();
    bool bCallOff = false;
    if (bModern && IsThrowing())
        bCallOff = !bActive || lState != MODERN_THROW_RELEASE;
    if (!bCallOff && !IsThrowing()) {
        const bool bWind = bModern ? bActive && m_pHitman->m_bThrowItem : m_pHitman->ActionThrowItem();
        const bool first = g_pSysInterface->FrameTime == m_fTimeThrowStart;
        // The key may already be up when the queued action starts.
        const float lead = first && !bModern ? InputThrowLead(g_pSysInterface->m_bUseGameController ? 0.7f : 0.2f) : 0.0f;
        m_fTimeThrowStart -= lead;
        // Include the interval up to release, even if the last held frame
        // was a long one. The tightening clip and force share this clock.
        const float elapsed = g_pSysInterface->FrameTime - m_fTimeThrowStart;
        // The retail press-to-action and last-held samples cost two
        // updates. Retain their duration at the measured PC reference.
        const float delay = small && !bModern ? 2.0f / SmallThrowReferenceRate : 0.0f;
        const float charge = (elapsed > delay ? elapsed - delay : 0.0f) / (static_cast<float>(m_iNrFrames) * 0.04f);
        m_fForce = charge < 8191.0f / 8192.0f ? charge : 8191.0f / 8192.0f;
        if (bWind || (first && lead == 0.0f)) {
            if (m_pHitman->IsOnMovementGuide()) {
                return false;
            }
            m_fAnimPrc = m_fForce;
            m_pHitman->SetBoneFrameBlend(m_pAnimThrowTighten, m_fAnimPrc, 0.0f, false, 0);
            return true;
        }
        bCallOff = bModern && (!bActive || lState != MODERN_THROW_RELEASE);
    }
    if (bCallOff) {
        // The wind-up played backwards from its end over its own length; then
        // the action ends and 47 keeps the item.
        if (m_pHitman->IsOnMovementGuide()) {
            return false;
        }
        // Execute resets this on every throw, including after a mission restart.
        if (m_fTimeThrowEnd < 0.0f) {
            m_fTimeThrowEnd = g_pSysInterface->FrameTime;
            if (PortTraceModern())
                SDL_Log("modern throw: called off");
        }
        float fPercent = static_cast<float>(g_pSysInterface->FrameTime - m_fTimeThrowEnd) / (static_cast<float>(m_iNrFrames) * 0.04f);
        fPercent = fPercent < 1.0f ? fPercent : 1.0f;
        m_fAnimPrc = fPercent;
        m_fForce = fPercent;
        m_pHitman->SetBoneFrameBlend(m_pAnimThrowTighten, 1.0f - fPercent, 0.0f, false, 0);
        return m_fAnimPrc != 1.0f;
    }
    if (!IsThrowing()) {
        if (PortTraceModern())
            SDL_Log("modern throw: release after %.2f s", static_cast<float>(g_pSysInterface->FrameTime - m_fTimeThrowStart));
        V3 v0;
        // The first step with the button up already belongs to the PC
        // small-item release. Large items retain the gameplay interval deadline.
        m_fTimeThrow = small ? static_cast<float>(g_pSysInterface->PreFrameTime)
                             : static_cast<float>(g_pSysInterface->FrameTime) + GameplayBoundaryTicks() / 1024.0f;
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
    const float elapsed = static_cast<float>(g_pSysInterface->FrameTime - m_fTimeThrow);
    const float duration = static_cast<float>(m_iNrFrames) * 0.04f;
    const float fPercent = (elapsed > 0.0f ? elapsed : 0.0f) / duration;
    const float dt = g_pSysInterface->DeltaFrameTime;
    const float fForceAdjust = small ? SmallThrowForceAdjust() : ThrowForceAdjust(dt, PS2FrameRate());
    const float fForceMul = small ? 6.5f : 4.5f;
    const float fThrowStrength = m_fForce * fForceMul * fForceAdjust;
    if (m_fThrowReleaseCheckPrc <= fPercent && !m_bThrowCheckedForColi && !m_bItemSlippedInElevator) {
        m_bThrowCheckedForColi = true;
        if (CheckForColi()) {
            ReleaseItem(fThrowStrength);
        }
    }
    float pose = fPercent < 1.0f ? fPercent : 1.0f;
    if (!m_bThrown && !m_bItemSlippedInElevator) {
        // ReleaseItem reads the previously evaluated hand. Sample the last
        // retail pose before CONTACT once, even if a long step crosses both.
        const int contact = static_cast<int>(m_fThrowReleasePrc * m_iNrFrames + 0.5f);
        const float handTime = (contact * SmallThrowReferenceRate / 25) / static_cast<float>(SmallThrowReferenceRate);
        if (small && FrameDeadlineReached(elapsed, handTime) && !FrameDeadlineReached(elapsed - dt, handTime))
            pose = handTime / duration;
        // The two hand matrices also encode the spin in SetVelocity.
        // Match their separation to the displacement's solver interval.
        else if (small && elapsed < handTime && FrameDeadlineReached(elapsed + dt, handTime))
            pose = (handTime - SmallThrowStep) / duration;
        else if (fPercent >= m_fThrowReleasePrc)
            ReleaseItem(fThrowStrength);
    }
    m_pHitman->SetBoneFrameBlend(m_pAnim, pose, 0.0f, false, 0);
    m_pHitman->GetIKBoneMat(m_pHitman->RHandBoneIndex(), m_LastItemRot);
    if (fPercent <= 1.0f) {
        return true;
    }
    return false;
}
