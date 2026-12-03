// The cameras' crouch and sneak offsets, kept out of the game source
// (port/overrides.json, docs/development/port/overrides.md): the camera eases to
// them as fast per second at any frame rate (docs/guide/frame-rate.md).
#include "hitman3/camera/hm3camerabase.h"
#include "hitman3/camera/hm3cameraconsole.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "openblood/replaceable.h"
#include "hitman3/camera/hm3camera.h"
#include "engine/geomsbase/zcamera.h"
#include "engine/serializerlib/serializerstream.h"
#include "engine/zstdlib/zmath.h"
#include "engine/fysix/fysix_vector.h"
#include "engine/geomsextend/ziklnkobj.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/zhitman3movement.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/camera/hm3camera1stperson.h"
#include "engine/zstdlib/extpolymath.h"
#include "engine/system/abs.h"
#include "engine/system/minmaxoperator.h"
#include "engine/system/_sdl/frameratesdl.h"
#include "engine/system/sysinterface.h"
#include <SDL3/SDL.h>

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

// The offsets of hm3camerabase.cpp and hm3camera1stperson.cpp, file-level
// constants there.
namespace {
const float s_BaseCrouchOffset[3] = { 0.0f, -32.0f, 0.0f };
const float s_BaseSneakOffset[3] = { 0.0f, -12.0f, 0.0f };
const float s_FirstPersonCrouchOffset[3] = { 0.0f, -55.0f, 0.0f };
const float s_FirstPersonSneakOffset[3] = { 0.0f, -12.0f, 0.0f };
} // namespace

// Port copy of ZHM3CameraBase::AddPoseOffset (src/hitman3/camera/hm3camerabase.cpp, 0x003071d4).
void ZHM3CameraBase::AddPoseOffset(V3 &p0)
{
    if (Hitman()->GetActiveMovementType() != MC_BASEMOVE && Hitman()->GetActiveMovementType() != HM3MC_HUMANSHIELD)
        return;
    // Port: the camera eases to its crouch and sneak offsets by a fixed part of
    // the way each frame; that part is per 1/30 s here.
    if (Hitman()->GetHumanShieldTarget() && Hitman()->GetMovementHumanShield()->IsReloading()) {
        vpul(m_vPoseOffset, m_vPoseOffset, s_BaseSneakOffset, PS2FrameLerp(0.025f));
    } else if (Hitman()->IsCrouchingMode(true)) {
        vpul(m_vPoseOffset, m_vPoseOffset, s_BaseCrouchOffset, PS2FrameLerp(0.025f));
    } else if (Hitman()->IsSneakingMode(true)) {
        vpul(m_vPoseOffset, m_vPoseOffset, s_BaseSneakOffset, PS2FrameLerp(0.025f));
    } else if (v2len(m_vPoseOffset) != 0.0f) {
        V3 vOrigo;
        vset(vOrigo, 0.0f, 0.0f, 0.0f);
        vpul(m_vPoseOffset, m_vPoseOffset, vOrigo, PS2FrameLerp(0.04f));
    }
    vadd(p0, p0, m_vPoseOffset);
}

// Port copy of ZHM3Camera1stPerson::AddPoseOffset (src/hitman3/camera/hm3camera1stperson.cpp, 0x0030a864).
void ZHM3Camera1stPerson::AddPoseOffset(V3 &p0)
{
    if (Hitman()->IsCrouchSneakingMode(true)) {
        // Port: the eases are per 1/30 s, as in ZHM3CameraBase::AddPoseOffset.
        if (Hitman()->IsCrouchingMode(true))
            vpul(m_vPoseOffset, m_vPoseOffset, s_FirstPersonCrouchOffset, PS2FrameLerp(0.05f));
        else
            vpul(m_vPoseOffset, m_vPoseOffset, s_FirstPersonSneakOffset, PS2FrameLerp(0.1f));
    } else if (v2len(m_vPoseOffset) != 0.0f) {
        V3 vOrigo;
        vset(vOrigo, 0.0f, 0.0f, 0.0f);
        vpul(m_vPoseOffset, m_vPoseOffset, vOrigo, PS2FrameLerp(0.4f));
    }
    vadd(p0, p0, m_vPoseOffset);
}

// 0x0030b58c: ZHM3CameraConsole::UpdateCameraPosition (316 bytes)
void ZHM3CameraConsole::UpdateCameraPosition(M33 &mCam, V3 &vCam)
{
    if (FollowGeom()) {
        // The original dispatches the input update through the base class.
        static_cast<ZHM3CameraBase *>(this)->UpdateInput();
        UpdateFocalPoint();
        V3 p0;
        V3 p1;
        CalculateCameraPosition(p0, p1);
        // Port: the over-the-shoulder view (LT held with the modern layout, or
        // aiming with the shoulder option). The camera moves there and back over
        // a fifth of a second, as Reprisal's does, rather than cutting.
        static float s_fShoulder = 0.0f;
        const bool bShoulder = (InputShoulderFocusHeld() && Hitman()->GetRHandWeapon()) ||
            (Hitman()->IsAiming() && BuiltinModOption("openblood.reprisal_aim", "shoulder"));
        const float fStep = SDL_clamp(g_pSysInterface->GetRealTimeDelta(), 0.0f, 0.1f) / 0.2f;
        s_fShoulder = bShoulder ? SDL_min(s_fShoulder + fStep, 1.0f) : SDL_max(s_fShoulder - fStep, 0.0f);
        if (s_fShoulder > 0.0f) {
            // Move in before the normal wall collision check. Slide the focal
            // point towards the same shoulder, keeping the aim direction.
            CalcCameraMatFromPosPos(mCam, p0, p1);
            const float *right = &mCam[6];
            V3 offset, shoulder;
            for (int i = 0; i < 3; ++i)
                offset[i] = right[i] * 33.0f;
            // Lower the focal point to frame the head just above the reticle.
            offset[1] -= 14.0f;
            vadd(shoulder, p1, offset);
            if (m_CamColi.CheckColi(p1, shoulder))
                vsetlen(offset, m_CamColi.GetColiLength());
            // Smoothstep of the ramp: no jolt at either end.
            const float t = s_fShoulder * s_fShoulder * (3.0f - 2.0f * s_fShoulder);
            for (int i = 0; i < 3; ++i) {
                const float fShoulderCam = p1[i] + (p0[i] - p1[i]) * 0.54f + offset[i];
                p0[i] += (fShoulderCam - p0[i]) * t;
                p1[i] += offset[i] * t;
            }
        }
        if (m_CamColi.CheckColi(p1, p0)) {
            V3 v0;
            vsub(v0, p0, p1);
            vsetlen(v0, m_CamColi.GetColiLength());
            vadd(p0, p1, v0);
        }
        vcopy(vCam, p0);
        CalcCameraMatFromPosPos(mCam, p0, p1);
    }
}
