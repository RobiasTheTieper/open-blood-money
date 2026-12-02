#include "hitman3/hitman3/_sdl/reprisaloptionssdl.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "engine/system/sysinterface.h"
#include "engine/system/cconfiguration.h"
#include "engine/mods/_sdl/modmanager.h"

bool ReprisalGraphicsOption(const char *pszKey)
{
    const SModSettingDef *pDef = ModManagerFindSetting("openblood.reprisal_graphics", pszKey);
    return !pDef || pDef->eType != MOD_SETTING_BOOL || pDef->bValueBool;
}

float ReprisalLastStandKills(float fGameKills)
{
    if (!BuiltinModOption("openblood.reprisal_weapons", "last_stand"))
        return fGameKills;
    // Feral's Reprisal: one head shot on the easiest difficulty, up to the
    // game's three on Professional.
    static const float s_afKills[] = { 1.0f, 2.0f, 3.0f, 3.0f };
    ZLevelLinking *pLinking = GetHM3GameData() ? GetHM3GameData()->GetLevelLinking() : 0;
    if (!pLinking)
        return fGameKills;
    const int32 lDifficulty = pLinking->GetDifficulty();
    if (lDifficulty < eROOKIE || lDifficulty > ePROFESSIONAL)
        return fGameKills;
    return s_afKills[lDifficulty];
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

void ReprisalApplyFrameOptions(ZHitman3 *pHitman)
{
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
