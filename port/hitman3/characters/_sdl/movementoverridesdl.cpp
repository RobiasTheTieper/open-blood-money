// 47's movement control's port behaviour: the game switches between pad and mouse
// movement as the PC version does (g_pSysInterface->m_bUseGameController), and the
// stick's turn takes the frame's share of a 1/30 s frame.
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "hitman3/characters/zhitman3movementcontrol.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/zhitman3actions.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/camera/hm3camera.h"
#include "hitman3/camera/hm3camerabase.h"
#include "engine/system/sysinterface.h"
#include "engine/system/actions_new.h"
#include "engine/system/cconfiguration.h"
#include "engine/zstdlib/zmath.h"
#include "engine/serializerlib/serializerstream.h"
#include "engine/serializerlib/inputstreambase.h"
#include "engine/system/_ps2/dot.h"
#include "engine/system/abs.h"
#include "engine/system/sqrt.h"
#include "engine/system/minmaxoperator.h"
#include "openblood/crt.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "engine/system/_sdl/portoverride.h"

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

#include "engine/system/_sdl/inputportsdl.h"

// The PC version's switch between pad and mouse movement (the PS2 reads the
// UseGameController action).
static inline bool UsesGamepadMovement()
{
    return g_pSysInterface->m_bUseGameController;
}

static const float GAMEPAD_RECOIL_SCALE = 0.5f; // as in src/hitman3/characters/zhitman3movementcontrol.cpp

// Port copy of ZHM3MovementControl::Update (src/hitman3/characters/zhitman3movementcontrol.cpp, 0x00362a40).
void ZHM3MovementControl::Update()
{
    m_pTurnEaseInOut->Update();
    if (m_pCurrentControl) {
        bool console = m_pCurrentControl == m_pControlConsole || m_pCurrentControl == m_pControlConsoleStrafe;
        if (console != UsesGamepadMovement()) {
            bool strafe = m_pCurrentControl == m_pControlConsoleStrafe || m_pCurrentControl == m_pControlMouseStrafe;
            SetMovementControlType(strafe ? eHM3FirstPerson : eHM3ThirPerson);
        }
        m_pCurrentControl->Update();
    }
}

// Port copy of ZHM3MovementControl::SetTurn (src/hitman3/characters/zhitman3movementcontrol.cpp, 0x00362af0).
void ZHM3MovementControl::SetTurn(V2 &v0)
{
    m_vTurn[0] = v0[0] * m_vTurnMultiplier[0];
    m_vTurn[1] = v0[1] * m_vTurnMultiplier[1];
    // The cameras add m_vTurn to their angles once a frame. The stick's turn
    // is a deflection, so faster frames take a smaller share of it; the
    // mouse's and direct touch drag's are the motion during the frame already.
    if (UsesGamepadMovement() && !TouchControlsDirectLookActive()) {
        float fFraction = PS2FrameFraction();
        m_vTurn[0] *= fFraction;
        m_vTurn[1] *= fFraction;
    }
}

// Port copy of ZHM3MovementControl::SetMovementControlType (src/hitman3/characters/zhitman3movementcontrol.cpp, 0x00362b14).
void ZHM3MovementControl::SetMovementControlType(EMovementType eType)
{
    switch (eType) {
    case eHM3FirstPerson:
        m_pCurrentControl = UsesGamepadMovement() ? static_cast<ZHitman3ControlBase *>(m_pControlConsoleStrafe) : m_pControlMouseStrafe;
        break;
    case eHM3ThirPerson:
        m_pCurrentControl = UsesGamepadMovement() ? static_cast<ZHitman3ControlBase *>(m_pControlConsole) : m_pControlMouse;
        break;
    }
    m_pCurrentControl->Activate();
}

// Port copy of ZHitman3ControlBase::SetTurn (src/hitman3/characters/zhitman3movementcontrol.cpp, 0x003631b8).
void ZHitman3ControlBase::SetTurn(V2 &vTurn)
{
    if (UsesGamepadMovement() && !TouchControlsDirectLookActive()) {
        if (v2len(vTurn) != 0.0f) {
            v2scalar(vTurn, m_pControl->m_pTurnEaseInOut->GetValue());
            m_pControl->m_pTurnEaseInOut->SetActive(true);
        } else {
            m_pControl->m_pTurnEaseInOut->SetActive(false);
        }
    }
    V2 vScale;
    vScale[0] = GetRecoilScaleX();
    vScale[1] = GetRecoilScaleY();
    if (UsesGamepadMovement()) {
        vScale[0] *= GAMEPAD_RECOIL_SCALE;
        vScale[1] *= GAMEPAD_RECOIL_SCALE;
    }
    GetHM3GameData()->GetHitman()->AddRecoil(vTurn, vScale);
    m_pControl->SetTurn(vTurn);
    float fTurnSpeed = ZAbs(vTurn[0]);
    SetTurnSpeed(fTurnSpeed);
}
