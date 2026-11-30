// 47's input control's port behaviour: the PC version's run key.
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "hitman3/characters/zhitman3.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/serializerlib/serializerstream.h"
#include "engine/serializerlib/inputstreambase.h"
#include "engine/system/actions_new.h"
#include "engine/system/sysinterface.h"
#include "openblood/crt.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "engine/system/_sdl/portoverride.h"

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

// The unit's action handles the copy uses (OBM_STATIC in src/hitman3/characters/zhitman3inputcontrol.cpp).
extern Action::ZHandle a_LeanOutLeft;
extern Action::ZHandle a_LeanOutLeftShoot;
extern Action::ZHandle a_LeanOutRight;
extern Action::ZHandle a_LeanOutRightShoot;
extern Action::ZHandle a_Run;
extern Action::ZHandle a_crouch;

// Port copy of ZHM3InputControl::UpdateBaseMovementsConsole (src/hitman3/characters/zhitman3inputcontrol.cpp, 0x0034b1d8).
void ZHM3InputControl::UpdateBaseMovementsConsole()
{
    m_Movements.m_bRun = a_Run.Digital();
    m_Movements.m_bLeanLeftShoot = a_LeanOutLeftShoot.Digital();
    m_Movements.m_bLeanRightShoot = a_LeanOutRightShoot.Digital();
    m_Movements.m_bLeanLeft = a_LeanOutLeft.Digital();
    m_Movements.m_bLeanRight = a_LeanOutRight.Digital();
    m_Movements.m_bCrouchSneak = a_crouch.Digital();
    m_Movements.m_bMovementIncrease = false;
    m_Movements.m_bMovementDecrease = false;
}
