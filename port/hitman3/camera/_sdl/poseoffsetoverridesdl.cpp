// The cameras' crouch and sneak offsets, kept out of the game source
// (port/overrides.json, docs/development/port/overrides.md): the camera eases to
// them as fast per second at any frame rate (docs/guide/frame-rate.md). And the
// third-person camera's Reprisal shoulder view and aim assist.
#include "hitman3/camera/hm3camerabase.h"
#include "hitman3/characters/hm3actor.h"
#include "hitman3/characters/hm3items.h"
#include "engine/drawing/renderbase.h"
#include "engine/drawing/renderdrawbase.h"
#include "engine/camera/zbasecamera.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/eventsbase/coli.h"
#include "engine/geomsbase/zroom.h"
#include "engine/geomsextend/zlnkwhands.h"
#include "hitman3/characters/hm3segmentedlinecoli.h"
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

// The PS2's focal point offsets (hm3cameraconsole.cpp): to the side of 47 (H) and
// below his focal point (V), with and without a weapon in his hands.
extern float g_fDistFromFocalH;
extern float g_fDistFromFocalV;
extern float g_fDistFromFocalVArmed;
extern float g_fDistFromFocalHArmed;

namespace {
// The PS2's values of those, and the camera's distance.
const float PS2_H = 7.0f;
const float PS2_V = 17.0f;
const float PS2_ARMED_H = 15.0f;
const float PS2_ARMED_V = -1.0f;
// Reprisal's (its CameraNormal* and CameraShoulder* settings' defaults). With the
// modern layout the normal camera takes its normal ones. Its shoulder camera is
// the same camera at half the distance.
const float REPRISAL_H = 40.0f;
const float REPRISAL_V = 17.0f;
const float REPRISAL_ARMED_H = 40.0f;
const float REPRISAL_ARMED_V = 15.0f;
const float SHOULDER_H = 22.0f;
const float SHOULDER_V = 7.0f;
const float SHOULDER_ARMED_H = 40.0f;
const float SHOULDER_ARMED_V = 17.0f;
const float SHOULDER_DIST = 125.0f;
// Reprisal moves between the two at an even pace: 0.3 s in, 0.4 s out.
const float SHOULDER_IN_S = 0.3f;
const float SHOULDER_OUT_S = 0.4f;
// The look speed in the shoulder camera (ShoulderSlowPercent).
const float SHOULDER_LOOK = 0.67f;
// Reprisal's aim assist, measured as the game's auto-aim measures a target
// (ZHitman3AutoAim::IsCoordInBounds): world units across and up from the aim line,
// in the camera's frame at the target's distance. LT pressed with a firearm locks
// on to the nearest person within the lock area and turns the camera to them at
// LOCK_TURN radians a second until LT is let go or the right stick moves. While
// aiming, the look speed falls to ASSIST_SLOW on a person, rising to full at
// ASSIST_AREA_X + ASSIST_AREA_Y (AimAssistSlowness, AimAssistArea*,
// AutoAimGamepadArea*).
const float LOCK_AREA_X = 130.0f;
const float LOCK_AREA_Y = 170.0f;
const float LOCK_TURN = 1.9f;
const float ASSIST_AREA_X = 100.0f;
const float ASSIST_AREA_Y = 140.0f;
const float ASSIST_SLOW = 0.3f;
} // namespace

// Reprisal's one aim assist choice: off, auto aim (the look slows over people
// while aiming) or lock-on (that, and LT locks on). Lock-on needs the modern
// layout's LT, so the original controls stay as they were unless auto aim is
// chosen (Reprisal's classic layouts offer only that). Gyro aim turns aim
// assist off, as Reprisal keeps the two apart.
enum {
    AIM_ASSIST_OFF = 0,
    AIM_ASSIST_AUTO = 1,
    AIM_ASSIST_LOCKON = 2
};

static int32 AimAssistMode(bool bModern)
{
    if (BuiltinModOption("openblood.reprisal_aim", "gyro"))
        return AIM_ASSIST_OFF;
    const SModSettingDef *pMode = ModManagerFindSetting("openblood.reprisal_aim", "aim_assist");
    const int32 lMode = pMode && pMode->eType == MOD_SETTING_CHOICE ? pMode->lValueChoice : AIM_ASSIST_OFF;
    if (lMode == AIM_ASSIST_LOCKON && !bModern)
        return AIM_ASSIST_OFF;
    return lMode >= AIM_ASSIST_OFF && lMode <= AIM_ASSIST_LOCKON ? lMode : AIM_ASSIST_OFF;
}

// Whether the camera sees the person, as ZHitman3AutoAim::CheckLOS does: the aim
// line already on them, or nothing of the background between.
static bool AimAssistSees(ZBaseGeom *pBaseGeom)
{
    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    ZGEOM *pAimedGeom = pHitman->m_pSegAimColi ? pHitman->m_pSegAimColi->GetColiGeom() : 0;
    if (pAimedGeom && pAimedGeom == pBaseGeom->m_pExtraGeom)
        return true;
    ZGEOM *pCamera = ZGEOM::RefToPtr(g_pSysInterface->WindowFirst->GetCamera(0));
    V3 p1;
    V3 p2;
    vsetzero(p1);
    pCamera->GetRootPoint(p1);
    if (IsGeomType<ZLNKWHANDS>(pBaseGeom)) {
        ZLNKWHANDS *pHands = static_cast<ZLNKWHANDS *>(pBaseGeom->m_pExtraGeom);
        pHands->GetIKBonePos(pHands->NeckBoneIndex(), p2);
        pHands->GetRootPoint(p2);
        p2[1] -= 20.0f;
    } else {
        vcopy(p2, pBaseGeom->m_vCen);
        pBaseGeom->GetRootPoint(p2);
    }
    V3 v0;
    V3 v1;
    vsub(v0, p2, p1);
    vsetzero(v1);
    vaddscalar(v1, v0, 50.0f);
    COLI coli;
    vcopy(coli.lp, p1);
    vcopy(coli.ln, v1);
    coli.m_bBothSides = false;
    const int32 iControl = pHitman->m_pBaseGeom->m_lControl & COLIMASK_Background;
    pHitman->m_pBaseGeom->SetControl(0, iControl);
    const bool bColi = g_pEngineData->m_pRoot->ChkLineColi(&coli, GT_StdObjs, COLIMASK_Background, -1, true, true);
    pHitman->m_pBaseGeom->SetControl(iControl, 0);
    return !bColi || coli.ColiRef == pBaseGeom->m_pExtraGeom->GetRef();
}

// The person nearest the aim line within fHalfX across and fHalfY up or down of
// it, as ZHitman3AutoAim::Update chooses: alive, human, a target for the auto-aim,
// drawn last frame, in front, within 40 m and seen. Their place in the camera's
// frame (pvCoord, its z their distance) and their middle in the world (pvWorld).
static ZHM3Actor *AimAssistTarget(float fHalfX, float fHalfY, float *pvCoord, float *pvWorld)
{
    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    ZCAMERA *pCamera = static_cast<ZCAMERA *>(ZGEOM::RefToPtr(g_pSysInterface->WindowFirst->GetCamera(0)));
    if (!pHitman || !pCamera)
        return 0;
    V3 vHitman;
    vsetzero(vHitman);
    pHitman->GetRootPoint(vHitman);
    ZBaseGeom *apBones[128];
    const uint32 lCount = IDraw::Instance().GetVisibleBoneObjects(apBones, 128);
    ZHM3Actor *pBest = 0;
    float fBest = 1e30f;
    for (uint32 i = 0; i < lCount; i++) {
        ZBaseGeom *pBaseGeom = apBones[i];
        if (!pBaseGeom || (pBaseGeom->m_lControl & BASEGEOM_OwnerDraw))
            continue;
        ZHM3Actor *pActor = static_cast<ZHM3Actor *>(pBaseGeom->m_pExtraGeom);
        if (IsGeomType<ZHitman3>(pActor) || !IsGeomType<ZHM3Actor>(pActor) || pActor->GetActorState() == ZActor::ACTORSTATE_DEAD ||
            pActor->m_eActorSpecies != eHuman || !pActor->GetAutoAimTarget() || pHitman->GetHumanShieldTarget() == pActor)
            continue;
        M33 mRoot;
        V3 vRoot;
        V3 vWorld;
        pActor->GetRootTM(mRoot, vRoot);
        vmmul(vWorld, pActor->m_pBaseGeom->m_vCen, mRoot);
        vadd(vWorld, vWorld, vRoot);
        V3 vLocal;
        vcopy(vLocal, vWorld);
        pCamera->GetLocalPoint(vLocal);
        if (vLocal[2] < 0.0f || ZAbs(vLocal[0]) > fHalfX || ZAbs(vLocal[1]) > fHalfY)
            continue;
        const float fValue = SDL_sqrtf(vLocal[0] * vLocal[0] + vLocal[1] * vLocal[1]);
        if (fValue >= fBest || vdist(vWorld, vHitman) > 4000.0f || !AimAssistSees(pBaseGeom))
            continue;
        pBest = pActor;
        fBest = fValue;
        vcopy(pvCoord, vLocal);
        vcopy(pvWorld, vWorld);
    }
    return pBest;
}

// Port copy of 0x0030b58c: ZHM3CameraConsole::UpdateCameraPosition (316 bytes) (src/hitman3/camera/hm3cameraconsole.cpp)
void ZHM3CameraConsole::UpdateCameraPosition(M33 &mCam, V3 &vCam)
{
    if (FollowGeom()) {
        // The original dispatches the input update through the base class.
        static_cast<ZHM3CameraBase *>(this)->UpdateInput();
        // Port: Reprisal's shoulder camera, with LT held under the modern layout
        // (armed or not), or while aiming with the shoulder option. It moves in
        // to SHOULDER_DIST with its own focal point offsets, at an even pace.
        ZHitman3 *pHitman = Hitman();
        const bool bModern = InputModernLayout();
        const bool bShoulder = bModern ? InputShoulderFocusHeld() : pHitman->IsAiming() && BuiltinModOption("openblood.reprisal_aim", "shoulder");
        static float s_fShoulder = 0.0f;
        const float fRealDelta = SDL_clamp(g_pSysInterface->GetRealTimeDelta(), 0.0f, 0.1f);
        s_fShoulder = bShoulder ? SDL_min(s_fShoulder + fRealDelta / SHOULDER_IN_S, 1.0f) : SDL_max(s_fShoulder - fRealDelta / SHOULDER_OUT_S, 0.0f);
        const float s = s_fShoulder;
        // UpdateFocalPoint eases the camera's offsets to these.
        g_fDistFromFocalH = (bModern ? REPRISAL_H : PS2_H) * (1.0f - s) + SHOULDER_H * s;
        g_fDistFromFocalV = (bModern ? REPRISAL_V : PS2_V) * (1.0f - s) + SHOULDER_V * s;
        g_fDistFromFocalHArmed = (bModern ? REPRISAL_ARMED_H : PS2_ARMED_H) * (1.0f - s) + SHOULDER_ARMED_H * s;
        g_fDistFromFocalVArmed = (bModern ? REPRISAL_ARMED_V : PS2_ARMED_V) * (1.0f - s) + SHOULDER_ARMED_V * s;
        // Port: Reprisal's aim assist (AimAssistMode).
        float fLook = bShoulder ? SHOULDER_LOOK : 1.0f;
        static REF s_rLock = 0;
        static bool s_bWasShoulder = false;
        ZItemWeapon *pWeapon = pHitman->GetRHandWeapon();
        const int32 lAssist = pWeapon && pWeapon->GetWeaponTemplate()->CanFireProjectiles() ? AimAssistMode(bModern) : AIM_ASSIST_OFF;
        const bool bAssist = lAssist != AIM_ASSIST_OFF;
        V3 vCoord;
        V3 vWorld;
        if (bShoulder && !s_bWasShoulder) {
            ZHM3Actor *pLock = lAssist == AIM_ASSIST_LOCKON ? AimAssistTarget(LOCK_AREA_X, LOCK_AREA_Y, vCoord, vWorld) : 0;
            s_rLock = pLock ? pLock->GetRef() : 0;
            if (SDL_getenv("OPENBLOOD_TRACE_MODERN"))
                SDL_Log("modern aim: lock %p", static_cast<void *>(pLock));
        }
        s_bWasShoulder = bShoulder;
        if (!bShoulder || lAssist != AIM_ASSIST_LOCKON || InputLookStickMoved())
            s_rLock = 0;
        ZHM3Actor *pLock = s_rLock ? static_cast<ZHM3Actor *>(ZGEOM::RefToPtr(s_rLock)) : 0;
        if (pLock && (!IsGeomType<ZHM3Actor>(pLock) || pLock->GetActorState() == ZActor::ACTORSTATE_DEAD)) {
            pLock = 0;
            s_rLock = 0;
        }
        if (pLock) {
            // Turn towards the person's middle, seen from the focal point, as
            // SampleViewPosition sets the angles to look at a point.
            M33 mRoot;
            V3 vRoot;
            pLock->GetRootTM(mRoot, vRoot);
            vmmul(vWorld, pLock->m_pBaseGeom->m_vCen, mRoot);
            vadd(vWorld, vWorld, vRoot);
            V3 v0;
            vsub(v0, vWorld, m_vFocalPoint);
            if (vlen(v0) > 1.0f) {
                vnorm(v0);
                const float fPitch = -fast_asin(SDL_clamp(v0[1], -1.0f, 1.0f));
                const float fYaw = GetAngle(-v0[2], v0[0]);
                float fDYaw = SDL_fmodf(fYaw - m_fAngleYaw, 6.2831855f);
                if (fDYaw > 3.1415927f)
                    fDYaw -= 6.2831855f;
                else if (fDYaw < -3.1415927f)
                    fDYaw += 6.2831855f;
                const float fDPitch = fPitch - m_fAnglePitch;
                const float fTurn = SDL_sqrtf(fDYaw * fDYaw + fDPitch * fDPitch);
                const float fStep = LOCK_TURN * SDL_clamp(g_pSysInterface->DeltaFrameTime, 0.0f, 0.1f);
                const float fPart = fTurn > fStep ? fStep / fTurn : 1.0f;
                m_fAngleYaw += fDYaw * fPart;
                m_fAnglePitch += fDPitch * fPart;
                if (m_fAngleYaw >= 6.2831855f)
                    m_fAngleYaw -= 6.2831855f;
                else if (m_fAngleYaw < 0.0f)
                    m_fAngleYaw += 6.2831855f;
            }
        }
        if (bAssist && pHitman->IsAiming() && !BuiltinModOption("openblood.aim_slowdown", "enabled") &&
            AimAssistTarget(ASSIST_AREA_X, ASSIST_AREA_Y, vCoord, vWorld)) {
            const float fOff = SDL_min((ZAbs(vCoord[0]) + ZAbs(vCoord[1])) / (ASSIST_AREA_X + ASSIST_AREA_Y), 1.0f);
            fLook *= ASSIST_SLOW + (1.0f - ASSIST_SLOW) * fOff;
        }
        InputSetAimLookScale(fLook);
        UpdateFocalPoint();
        V3 p0;
        V3 p1;
        CalculateCameraPosition(p0, p1);
        // Port: the shoulder camera's distance, before the wall check.
        if (s > 0.0f) {
            V3 v0;
            vsub(v0, p0, p1);
            const float fDist = vlen(v0);
            if (fDist > 0.001f) {
                vsetlen(v0, fDist + (SHOULDER_DIST - fDist) * s);
                vadd(p0, p1, v0);
            }
        }
        if (m_CamColi.CheckColi(p1, p0)) {
            V3 v0;
            vsub(v0, p0, p1);
            vsetlen(v0, m_CamColi.GetColiLength());
            vadd(p0, p1, v0);
        }
        // OPENBLOOD_TRACE_MODERN=1 logs the shoulder camera's progress, its
        // distance, offsets and look speed, while it moves and twice a second.
        static uint32 s_lTraceFrame = 0;
        if (SDL_getenv("OPENBLOOD_TRACE_MODERN") && ((s > 0.0f && s < 1.0f) || ++s_lTraceFrame % 15 == 0)) {
            V3 v0;
            vsub(v0, p0, p1);
            SDL_Log("modern cam: shoulder %.2f dist %.0f side %.1f drop %.1f look %.2f lock %d aiming %d", s, vlen(v0), m_fDistFromFocalH,
                m_fDistFromFocalV, fLook, pLock != 0, pHitman->IsAiming());
        }
        vcopy(vCam, p0);
        CalcCameraMatFromPosPos(mCam, p0, p1);
    }
}
