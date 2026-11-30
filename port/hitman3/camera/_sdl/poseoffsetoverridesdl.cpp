// The cameras' crouch and sneak offsets, kept out of the game source
// (port/overrides.json, docs/development/port/overrides.md): the camera eases to
// them as fast per second at any frame rate (docs/guide/frame-rate.md).
#include "hitman3/camera/hm3camerabase.h"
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
