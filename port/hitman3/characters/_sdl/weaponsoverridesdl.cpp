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
#include "engine/mods/_sdl/modmanager.h"
#include "hitman3/gui/_sdl/menuportsdl.h"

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
    // The weapon removes this round from its magazine after the callback.
    if (pWeapon->GetProjectilesInMagazine() <= 1 && !g_pEngineData->m_bInfAmmo &&
        BuiltinModOption("openblood.reprisal_weapons", "hot_swap") &&
        pWeapon->GetWeaponTemplate()->CanFireProjectiles() && !GetNumberOfAmmoClips(pWeapon))
        PortRequestAmmoInventory(pWeapon->GetRef());
    PortModOnWeaponFired(pWeapon->GetRef());
}

// 0x003686f8: ZHM3WeaponsControl::CheckReloadWeapon (596 bytes)
void ZHM3WeaponsControl::CheckReloadWeapon(ZItemWeapon *pWeapon, bool bForce) {
    if (!pWeapon) {
        ZItem *pItem = m_pHitman->GetRHandItem();
        if (!IsGeomType<ZItemWeapon>(pItem)) {
            return;
        }
        pWeapon = static_cast<ZItemWeapon *>(pItem);
    }
    const bool autoReload = !pWeapon->GetProjectilesInMagazine() && !BuiltinModOption("openblood.reprisal_weapons", "manual_reload");
    if ((bForce || autoReload) && (GetNumberOfAmmoClips(pWeapon) || g_pEngineData->m_bInfAmmo)) {
        if (m_pHitman->m_pHumanShieldTarget && !m_pHitman->GetMovementHumanShield()->IsReloading()) {
            m_pHitman->GetMovementHumanShield()->ActivateReload();
            return;
        }
        if (m_pHitman->CurrentLnkActionId() == LNKACTION_ReloadItem || m_pHitman->CurrentLnkActionId() == LNKACTION_ReloadWeapon) {
            return;
        }
        if ((bForce && m_pHitman->m_pHumanShieldTarget) || !m_pHitman->m_pHumanShieldTarget) {
            if (!pWeapon->GetProjectilesInMagazine()) {
                m_bReloadCausedByEmptyWeapon = true;
            }
            m_pHitman->Reload(pWeapon);
            UpdateWeaponInfo(pWeapon);
        }
    } else if (!pWeapon->GetBulletInChamber() && m_iProjectilesInMagazine && m_pHitman->CurrentLnkActionId() != LNKACTION_ChamberItem && m_pHitman->CurrentLnkActionId() != LNKACTION_ChamberItemAlt) {
        m_pHitman->Chamber(pWeapon);
    }
}

// 0x00322a74: ZHitman3::IsAutoAimEnabled (40 bytes)
bool ZHitman3::IsAutoAimEnabled() const {
    if (BuiltinModOption("openblood.aim_slowdown", "enabled")) {
        const SModSettingDef *mode = ModManagerFindSetting("openblood.aim_slowdown", "mode");
        if (!mode || mode->lValueChoice != 1)
            return false;
        // A profile with stock auto-aim disabled skips the game's per-frame
        // target scan. Supply it when the mod explicitly selects Auto aim.
        if (!m_bAutoAimEnabled && m_pAutoAim) {
            static const ZHitman3AutoAim *lastAim;
            static uint32 lastFrame;
            const uint32 frame = g_pSysInterface->m_lFrameCount;
            if (lastAim != m_pAutoAim || lastFrame != frame) {
                lastAim = m_pAutoAim;
                lastFrame = frame;
                m_pAutoAim->Update();
            }
        }
        return true;
    }
    return m_bAutoAimEnabled || g_lEnableAutoAim != 0;
}
