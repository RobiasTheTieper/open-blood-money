#include "hitman3/hitman3/_sdl/reprisaloptionssdl.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "engine/system/sysinterface.h"
#include "engine/system/cconfiguration.h"
#include "engine/mods/_sdl/modmanager.h"
#include "hitman3/characters/zhitman3movement.h"
#include "engine/geomsextend/zmovement.h"
#include "engine/system/_sdl/portoverride.h"

OBM_PRIVATE_MEMBER(ReprisalSneakForward, ZMovementBaseMove, ZAnimVariationDefs, m_SneakForward);
OBM_PRIVATE_MEMBER(ReprisalCrouchForward, ZHM3MovementPrimaryMove, ZAnimVariationDefs, m_CrouchForward);

bool ReprisalGraphicsOption(const char *pszKey)
{
    const SModSettingDef *pDef = ModManagerFindSetting("openblood.reprisal_graphics", pszKey);
    return !pDef || pDef->eType != MOD_SETTING_BOOL || pDef->bValueBool;
}

// The difficulty, eROOKIE to ePROFESSIONAL, or -1.
static int32 ReprisalDifficulty()
{
    ZLevelLinking *pLinking = GetHM3GameData() ? GetHM3GameData()->GetLevelLinking() : 0;
    const int32 lDifficulty = pLinking ? pLinking->GetDifficulty() : -1;
    return lDifficulty >= eROOKIE && lDifficulty <= ePROFESSIONAL ? lDifficulty : -1;
}

float ReprisalLastStandKills(float fGameKills)
{
    if (!BuiltinModOption("openblood.reprisal_weapons", "last_stand"))
        return fGameKills;
    // Feral's Reprisal: one head shot on Rookie and Normal, two on Expert and
    // the game's three on Professional.
    static const float s_afKills[] = { 1.0f, 1.0f, 2.0f, 3.0f };
    const int32 lDifficulty = ReprisalDifficulty();
    return lDifficulty < 0 ? fGameKills : s_afKills[lDifficulty];
}

float ReprisalLastStandTimeToDie(float fGameTime)
{
    // Reprisal gives the last stand half as long again on Rookie.
    if (BuiltinModOption("openblood.reprisal_weapons", "last_stand") && ReprisalDifficulty() == eROOKIE)
        return fGameTime * 1.5f;
    return fGameTime;
}

float ReprisalLastStandGrace(float fGameGrace)
{
    // Reprisal's LastStandInvicibilityTime: five seconds after the revival, not two.
    return BuiltinModOption("openblood.reprisal_weapons", "last_stand") ? 5.0f : fGameGrace;
}

// What the game itself would have m_bWantBlood be: on, off with the NoBlood
// option (ZSysInterface's start-up), and then what the Graphics menu's Show
// Blood saved (ZDefaultOptions).
static bool GameWantsBlood()
{
    CConfiguration *pConfig = g_pSysInterface->GetConfiguration();
    if (pConfig && pConfig->GetGenericOption("WantBlood"))
        return pConfig->GetGenericBool("WantBlood", true);
    return !g_pSysInterface->GetOption("NoBlood", 0);
}

bool ReprisalHandling()
{
    return BuiltinModOption("openblood.reprisal_weapons", "handling");
}

// The speed a forward animation moves 47 at, from its cycle
// (ZAnimVariationDefs::SetAnimProperties), times fScale. The game sets it again
// whenever the animation's variation changes, so this runs every frame.
static void ScaleMoveSpeed(ZAnimVariationDefs &Defs, float fScale)
{
    if (!Defs.m_pLastAnimHeader)
        return;
    Defs.SetAnimProperties();
    Defs.m_fSpeed *= fScale;
}

void ReprisalApplyFrameOptions(ZHitman3 *pHitman)
{
    if (pHitman) {
        ZHM3MovementPrimaryMove *pMove = static_cast<ZHM3MovementPrimaryMove *>(pHitman->GetMovement(MC_BASEMOVE));
        if (pMove) {
            const float fScale = ReprisalHandling() ? 1.5f : 1.0f;
            ScaleMoveSpeed(pMove->*OBM_PRIVATE(ReprisalSneakForward), fScale);
            ScaleMoveSpeed(pMove->*OBM_PRIVATE(ReprisalCrouchForward), fScale);
        }
    }
    // Simplified strangle turns the game's own auto-crouch on; off, the
    // player's Controls menu choice comes back.
    static bool s_bCrouchForced = false;
    static bool s_bCrouchBefore = true;
    if (pHitman) {
        if (BuiltinModOption("openblood.reprisal_weapons", "simple_wire")) {
            if (!s_bCrouchForced) {
                s_bCrouchBefore = pHitman->m_bAutoCrouchWhenTighteningFiberWire;
                s_bCrouchForced = true;
            }
            pHitman->m_bAutoCrouchWhenTighteningFiberWire = true;
        } else if (s_bCrouchForced) {
            s_bCrouchForced = false;
            pHitman->m_bAutoCrouchWhenTighteningFiberWire = s_bCrouchBefore;
        }
    }
    if (!g_pSysInterface)
        return;
    static bool s_bBloodForcedOff = false;
    if (!ReprisalGraphicsOption("show_blood")) {
        s_bBloodForcedOff = true;
        g_pSysInterface->m_bWantBlood = false;
    } else if (s_bBloodForcedOff) {
        s_bBloodForcedOff = false;
        g_pSysInterface->m_bWantBlood = GameWantsBlood();
    }
}
