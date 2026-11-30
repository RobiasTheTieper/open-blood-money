// 47's weapon control's port behaviour, kept out of the game source
// (port/overrides.json, docs/development/port/overrides.md): the Lua mods hear of each
// round 47 fires (the weapon_fired event).
#include "engine/geomsextend/zlnkwhandsactions.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/hm3items.h"
#include "hitman3/characters/hm3segmentedlinecoli.h"
#include "hitman3/camera/hm3camera.h"
#include "hitman3/camera/hm3camerascope.h"
#include "hitman3/characters/zhitman3movement.h"
#include "hitman3/characters/zhitman3autoaim.h"
#include "hitman3/characters/hm3weapons.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/zstdlib/zmath.h"
#include "engine/system/abs.h"
#include "engine/serializerlib/serializerstream.h"
#include "engine/serializerlib/inputstreambase.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/geomsbase/zroom.h"
#include "engine/enginedata/enginedatabase.h"
#include "hitman3/gui/osd.h"
#include "engine/system/sysinput.h"
#include "engine/globals/globals.h"
#include "engine/system/_ps2/dot.h"
#include "engine/mods/_sdl/modhooks.h"

// Port copy of 0x00365f20: ZHM3WeaponsControl::WeaponRoundFire (376 bytes) (src/hitman3/characters/zhitman3weaponscontrol.cpp)
void ZHM3WeaponsControl::WeaponRoundFire(ZHM3ItemWeapon *pWeapon)
{
    if (m_pHitman->m_pCameraControl->GetCurrentCameraMode() == ZHM3Camera::eSniperScopeCamera) {
        m_pHitman->m_pCameraControl->BumpPerturbationValue(2.0f);
        if (m_pHitman->m_pCameraControl->GetCurrentCamera() &&
            !static_cast<ZHM3CameraScope *>(m_pHitman->m_pCameraControl->GetCurrentCamera())->IsUsingCenterCamera()) {
            m_pHitman->m_pCameraControl->BumpOverlayFire();
        }
    }
    ZHM3LevelControl *pLevelControl = GetHM3GameData()->GetLevelControl();
    if (pLevelControl) {
        pLevelControl->IncShotCount(pWeapon);
    }
    m_pHitman->FireShotNotify();
    switch (pWeapon->GetWeaponTemplate()->GetWeaponType()) {
    case WT_REVOLVER:
        SysInput::instance->GetNthDevicePtr(SysInput::eGAMECONTROL_TYPE, SysInput::instance->m_iActiveController)
            ->StartHaptic(HE_FIRESHOT_REVOLVER, 0.0f, 1.0f, false);
        break;
    case WT_PUMPGUN:
    case WT_SHOTGUN:
        SysInput::instance->GetNthDevicePtr(SysInput::eGAMECONTROL_TYPE, SysInput::instance->m_iActiveController)
            ->StartHaptic(HE_FIRESHOT_PUMPGUN, 0.0f, 1.0f, false);
        break;
    default:
        SysInput::instance->GetNthDevicePtr(SysInput::eGAMECONTROL_TYPE, SysInput::instance->m_iActiveController)
            ->StartHaptic(HE_FIRESHOT, 0.0f, 1.0f, false);
        break;
    }
    // Port: the Lua mods hear of the round.
    PortModOnWeaponFired(pWeapon->GetRef());
}
