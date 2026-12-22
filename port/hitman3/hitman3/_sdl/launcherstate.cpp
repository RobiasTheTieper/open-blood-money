#include "engine/drawing/_sdl/loadersequencesdl.h"
#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "engine/mods/_sdl/modfront.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/userfiles.h"
#include "hitman3/levelcontrol/levellinking.h"

using namespace LauncherUI;

namespace LauncherUI {

Navigation nav{};
SLauncher s_Launcher;

SLauncherOverlay s_Overlay;

SMenuInput s_Input;
SPage s_Page;
SFocusHighlightAnim s_FocusAnim;

// In the campaign order used by ZLevelLinking::s_asLevelname.
const char *const s_MissionNames[] = {
    "Death of a Showman", "A Vintage Year", "Curtains Down", "Flatline",
    "A New Life", "The Murder of Crows", "You Better Watch Out...",
    "Death on the Mississippi", "Till Death Do Us Part", "A House of Cards",
    "A Dance with the Devil", "Amendment XXV", "Requiem"
};
const char *const s_Difficulties[] = { "ROOKIE", "NORMAL", "EXPERT", "PROFESSIONAL" };
int s_iMission = LEVEL_M01, s_iDifficulty;
// Quick Play's notoriety (0..100 in tens), and the level the last quick start
// gave it to (-1 before one).
int s_iNotoriety;
static int s_lNotorietyLevel = -1;
bool s_bQuickStart;
// The game running was started by Quick Play (or --mission), without a
// main-menu gamemode, and the launcher screen it was started from.
static bool s_bQuickPlaySession;
ELauncherScreen s_eQuickPlayScreen = LAUNCHER_SCREEN_MAIN;
static bool s_bBriefingLoadout;
bool s_bAutoLoadProfile;
char s_szImportMessage[256];

// Why the last change of the save or settings directory did not take, for
// the Files tab, or 0.
const char *s_pszPathError;

int32 s_lDraggingSliderRow = -1;
int32 s_lDraggingSliderPage = -1;

static bool IsCustomMissionIndex(int iMission)
{
    return iMission >= static_cast<int>(IM_ARRAYSIZE(s_MissionNames));
}

const SModLevelDef *CustomMissionAt(int iMission)
{
    if (!IsCustomMissionIndex(iMission))
        return 0;
    return ModManagerLevelGet(iMission - static_cast<int>(IM_ARRAYSIZE(s_MissionNames)));
}

// The campaign slot a custom level plays in. A level with its own scenes
// (scene_code) gets a row of the table renamed (SetCustomLevelRow), which is
// never the training's (M00) or the last mission's (M13): those have no briefing
// and news scenes to follow. Both the renamed row and everything that reads the
// slot (the briefing scene, SetCurrentLevel, the loadout) use this one number;
// they used to clamp differently, so a level based on M00 or M13 renamed slot 1
// or 11 and started slot 0's or 12's briefing.
static int CustomLevelSlot(const SModLevelDef *pCustom)
{
    // The profile requires a valid, loadout-capable statistics index. Native
    // worlds never change the campaign scene table or use it for navigation.
    if (pCustom->szWorld[0])
        return LEVEL_M01;
    const int iLast = static_cast<int>(IM_ARRAYSIZE(s_MissionNames)) - 1;
    if (pCustom->szSceneCode[0])
        return SDL_clamp(pCustom->lMissionIndex, 1, iLast - 1);
    return SDL_clamp(pCustom->lMissionIndex, 0, iLast);
}

static int EffectiveMissionSlot()
{
    const SModLevelDef *pCustom = CustomMissionAt(s_iMission);
    if (pCustom)
        return CustomLevelSlot(pCustom);
    return SDL_clamp(s_iMission, LEVEL_M01, static_cast<int>(IM_ARRAYSIZE(s_MissionNames)) - 1);
}

bool HasLoadout()
{
    return ZLevelLinking::s_asLevelname[EffectiveMissionSlot()][WEAPONS][0] != 0;
}

// A custom level with a "scene_code" gets its own row of the level table while
// it is the active level. The campaign slot it plays in keeps its number (the
// loadout, statistics and profile), but the row's name becomes the code, so
// GetNextSceneName builds the level's own scene names (<code>/<code>_main,
// _postmission, _News) and the menus read its text under <code>/ in the LOC;
// the premission column names <code>/<code>_Premission. The disc's scenes are
// never replaced: the mod's raw/ files serve names the disc does not have
// (docs/modding/levels/front-end-scenes.md).
static void SetCustomLevelRow(const SModLevelDef *pCustom)
{
    static int s_iSavedSlot = -1;
    static const char *s_apszSaved[2];
    static char s_szCode[sizeof(SModLevelDef::szSceneCode)];
    static char s_szPremission[2 * sizeof(SModLevelDef::szSceneCode) + 16];
    if (s_iSavedSlot >= 0) {
        ZLevelLinking::s_asLevelname[s_iSavedSlot][NAME] = s_apszSaved[0];
        ZLevelLinking::s_asLevelname[s_iSavedSlot][INTERVIEW] = s_apszSaved[1];
        s_iSavedSlot = -1;
    }
    // A standalone level's scenes are OBM's: its texts must not be the slot's.
    if (!pCustom || (!pCustom->szSceneCode[0] && !pCustom->szWorld[0]))
        return;
    const int iSlot = CustomLevelSlot(pCustom);
    SDL_strlcpy(s_szCode, pCustom->szWorld[0] ? "OBM" : pCustom->szSceneCode, sizeof(s_szCode));
    SDL_snprintf(s_szPremission, sizeof(s_szPremission), "%s/%s_Premission", s_szCode, s_szCode);
    s_iSavedSlot = iSlot;
    s_apszSaved[0] = ZLevelLinking::s_asLevelname[iSlot][NAME];
    s_apszSaved[1] = ZLevelLinking::s_asLevelname[iSlot][INTERVIEW];
    ZLevelLinking::s_asLevelname[iSlot][NAME] = s_szCode;
    ZLevelLinking::s_asLevelname[iSlot][INTERVIEW] = s_szPremission;
    SDL_Log("launcher: level %s plays in slot %d as %s (briefing %s)", pCustom->szId, iSlot, s_szCode, s_szPremission);
}

static bool QuickStartUsesBriefing(const SModLevelDef *pCustom)
{
    const char *skip = SDL_getenv("OPENBLOOD_EDITOR_SKIP_BRIEFING");
    return pCustom && (pCustom->szSceneCode[0] || ModFrontUses(MOD_FRONT_BRIEFING)) && (!skip || SDL_strcmp(skip, "1") != 0);
}

} // namespace LauncherUI

const char *LauncherQuickStartScene()
{
    if (!s_bQuickStart) {
        // The campaign, perhaps after a level: nothing of it stays.
        ModManagerSetActiveCustomLevel("");
        ModFrontPrepare();
        SetCustomLevelRow(0);
        return 0;
    }
    static char szScene[96];
    if (const SModContract *pContract = ModContractsActive()) {
        ModManagerSetActiveCustomLevel("");
        ModFrontPrepare();
        SetCustomLevelRow(0);
        SDL_strlcpy(szScene, pContract->szScene, sizeof(szScene));
        return szScene;
    }
    const SModLevelDef *pCustom = CustomMissionAt(s_iMission);
    if (pCustom) {
        ModManagerSetActiveCustomLevel(pCustom->szId, pCustom->szModId);
        ModFrontPrepare();
        if (pCustom->szWorld[0] && !LoaderPrepareWorldSDL()) {
            SDL_Log("quick play: cannot load world for %s", pCustom->szId);
            ModManagerSetActiveCustomLevel("");
            s_bQuickStart = false;
            SetCustomLevelRow(0);
            return 0;
        }
        SetCustomLevelRow(pCustom);
        // A level with its own scenes starts at its briefing, as a campaign
        // mission does; LauncherApplyQuickStart sets the level table to match.
        if (QuickStartUsesBriefing(pCustom))
            SDL_strlcpy(szScene, ZLevelLinking::s_asLevelname[EffectiveMissionSlot()][INTERVIEW], sizeof(szScene));
        else
            SDL_strlcpy(szScene, pCustom->szBaseScene, sizeof(szScene));
        return szScene;
    }
    ModManagerSetActiveCustomLevel("");
    ModFrontPrepare();
    SetCustomLevelRow(0);
    const char *pszId = ZLevelLinking::s_asLevelname[EffectiveMissionSlot()][NAME];
    SDL_snprintf(szScene, sizeof(szScene), "%s/%s_Main", pszId, pszId);
    return szScene;
}

const char *LauncherTakePlayProfile()
{
    if (!s_bAutoLoadProfile)
        return 0;
    s_bAutoLoadProfile = false;
    return Settings().szAutoLoadProfile;
}

void LauncherApplyQuickStart(ZLevelLinking *pLevel)
{
    s_bBriefingLoadout = false;
    if (!s_bQuickStart)
        return;
    s_bQuickStart = false;
    pLevel->SetDifficulty(s_iDifficulty);
    pLevel->SetCurrentLevel(EffectiveMissionSlot());
    // The notoriety holds from the start, for what reads it while the level
    // loads; ZHM3LevelControl::PostInit2 sets it again after its rebuild.
    // Rookie has none, as in the game.
    s_lNotorietyLevel = EffectiveMissionSlot();
    pLevel->SetNotoriety(s_iDifficulty > 0 ? static_cast<uint32>(s_iNotoriety) : 0);
    pLevel->WriteGlobals();
    const SModLevelDef *pCustom = CustomMissionAt(s_iMission);
    if (QuickStartUsesBriefing(pCustom) && !ModContractsActive()) {
        s_bBriefingLoadout = HasLoadout();
        // The quick start opened the briefing (the INTERVIEW scene) itself: its
        // start button asks GetNextSceneName for what follows the briefing.
        pLevel->GetProfileHeader()->GetHeader()->nextSceneNameType = BRIEFING;
        pLevel->WriteGlobals();
    }
    // In a player's log.txt, the line that gives the same start with
    // --mission and --loadout.
    char szLoadout[LOADOUT_TEXT_MAX];
    szLoadout[0] = 0;
    if (HasLoadout())
        LoadoutToText(szLoadout, sizeof(szLoadout));
    SDL_Log("quick play: %s (slot %d), difficulty %d, notoriety %d, loadout %s%s%s",
        pCustom ? pCustom->szId : ZLevelLinking::s_asLevelname[EffectiveMissionSlot()][NAME],
        EffectiveMissionSlot(), s_iDifficulty, s_iDifficulty > 0 ? s_iNotoriety : 0, szLoadout[0] ? szLoadout : "none",
        ModContractsActive() ? ", contract " : "", ModContractsActive() ? ModContractsActive()->szId : "");
    if (HasLoadout())
        ApplyLauncherLoadout(pLevel, s_bBriefingLoadout);
}

bool LauncherRestoreBriefingLoadout(ZLevelLinking *pLevel)
{
    // Setup clears the suitcase on first entry. The options already had to be
    // available before Setup built the rows. Restore the selection just once
    // so opening details or returning to this screen preserves the user's edits.
    if (!s_bBriefingLoadout)
        return false;
    s_bBriefingLoadout = false;
    ApplyLauncherLoadout(pLevel, true);
    return true;
}

int LauncherQuickStartNotoriety(int lLevel)
{
    return lLevel == s_lNotorietyLevel ? s_iNotoriety : -1;
}

void LauncherSetCliQuickStart(int lMission, int lDifficulty, const char *pszLoadout, const char *pszContract)
{
    const SSettingsSDL &S = Settings();
    const int iMaxMission = static_cast<int>(IM_ARRAYSIZE(s_MissionNames)) + ModManagerLevelCount() - 1;
    s_iMission = SDL_clamp(lMission >= 0 ? lMission : S.lLastMission, LEVEL_M01, iMaxMission);
    s_iDifficulty = SDL_clamp(lDifficulty >= 0 ? lDifficulty : S.lLastDifficulty, 0, static_cast<int>(IM_ARRAYSIZE(s_Difficulties)) - 1);
    s_iNotoriety = SDL_clamp(S.lLastNotoriety, 0, 100) / 10 * 10;
    if (pszLoadout && pszLoadout[0]) {
        if (pszLoadout[0] >= '1' && pszLoadout[0] < '1' + LOADOUT_SLOTS && !pszLoadout[1])
            LoadoutFromText(S.aszLoadouts[pszLoadout[0] - '1']);
        else
            LoadoutFromText(pszLoadout);
    } else {
        LoadoutFromText(S.aszLoadouts[SDL_clamp(S.lLoadoutSlot, 0, LOADOUT_SLOTS - 1)]);
    }
    if (pszContract && pszContract[0]) {
        ModContractsRefresh();
        ModContractsSetActive(pszContract);
    } else {
        ModContractsSetActive("");
    }
    s_bQuickStart = true;
    s_bQuickPlaySession = true;
    s_eQuickPlayScreen = LAUNCHER_SCREEN_QUICK_START;
}

bool LauncherQuickPlaySession()
{
    return s_bQuickPlaySession;
}

namespace LauncherUI {

void ResetFocus(ELauncherScreen eScreen)
{
    nav.alFocus[eScreen] = 0;
}

void ReadLauncherPage(const SModInfo *pMod, const char *pszAction)
{
    SModJson *pNext = pMod ? ModLuaLauncherPage(pMod, pszAction) : 0;
    s_Page.pszHelp = 0;
    const char *pszPage = ModJsonString(pNext, "id", "");
    const bool bStay = pMod == nav.pPageMod && pszPage[0] && !SDL_strcmp(pszPage, ModJsonString(nav.pLuaPage, "id", ""));
    nav.pConfirmRow = 0;
    ModJsonFree(nav.pLuaPage);
    nav.pLuaPage = pNext;
    nav.pPageMod = pMod;
    s_Launcher.eScreen = LAUNCHER_SCREEN_LUA;
    if (!bStay) {
        int32 lIndex = 0;
        ResetFocus(LAUNCHER_SCREEN_LUA);
        const SModJson *pRows = ModJsonGet(pNext, "rows");
        if (pRows && pRows->eType == MOD_JSON_ARRAY) {
            for (uint32 i = 0; i < pRows->lCount && i < PAGE_MAX_ROWS; i++) {
                const SModJson *pRow = pRows->ppItems[i];
                if (!ModJsonString(pRow, "action", "")[0])
                    continue;
                if (ModJsonBool(pRow, "focus", false) && ModJsonBool(pRow, "enabled", true)) {
                    nav.alFocus[LAUNCHER_SCREEN_LUA] = lIndex;
                    break;
                }
                lIndex++;
            }
        }
        s_Page.bScrollToFocus = true;
    }
}

int32 LauncherModeCount(const SModInfo **ppFirst)
{
    int32 lCount = 0;
    for (int32 i = 0; i < ModManagerCount(); i++) {
        const SModInfo *pMod = ModManagerLauncherMode(i);
        if (!pMod)
            continue;
        if (!lCount && ppFirst)
            *ppFirst = pMod;
        lCount++;
    }
    return lCount;
}

// Every page is one level below the main menu, except a mod's own page,
// which goes back to the MODS list, and the Randomiser's Customise, which
// goes back to its main page.
void Back()
{
    nav.bBackFocused = false;
    if (s_Launcher.eScreen == LAUNCHER_SCREEN_LUA && nav.pPageMod) {
        if (nav.pConfirmRow) {
            nav.pConfirmRow = 0;
            nav.alFocus[LAUNCHER_SCREEN_LUA] = nav.lConfirmFocus;
            s_Page.bScrollToFocus = true;
            return;
        }
        const char *pszBack = ModJsonString(nav.pLuaPage, "back", "");
        if (pszBack[0]) {
            ReadLauncherPage(nav.pPageMod, pszBack);
            return;
        }
        if (LauncherModeCount(0) > 1) {
            ReadLauncherPage(0, 0);
            return;
        }
    }
    if (s_Launcher.eScreen == LAUNCHER_SCREEN_MODS && nav.szModPageId[0]) {
        nav.szModPageId[0] = 0;
        nav.alFocus[LAUNCHER_SCREEN_MODS] = nav.lModsListFocus;
        s_Page.bScrollToFocus = true;
        ModManagerSave();
        return;
    }
    if (s_Launcher.eScreen == LAUNCHER_SCREEN_RANDOMISER && nav.bRandomiserCustomise) {
        nav.bRandomiserCustomise = false;
        nav.alFocus[LAUNCHER_SCREEN_RANDOMISER] = nav.lRandomiserMainFocus;
        s_Page.bScrollToFocus = true;
        SettingsSave();
        ModManagerSave();
        return;
    }
    if (s_Launcher.eScreen == LAUNCHER_SCREEN_SETTINGS || s_Launcher.eScreen == LAUNCHER_SCREEN_QUICK_START ||
        s_Launcher.eScreen == LAUNCHER_SCREEN_RANDOMISER)
        SettingsSave();
    if (s_Launcher.eScreen == LAUNCHER_SCREEN_RANDOMISER)
        ModManagerSave();
    s_lDraggingSliderRow = -1;
    s_Launcher.eScreen = LAUNCHER_SCREEN_MAIN;
}

// pszGamemode: the main-menu gamemode the game runs (the Randomiser's page),
// "" for none.
void StartGame(bool bQuickStart, const char *pszGamemode)
{
    ModManagerSetLaunchGamemode(pszGamemode);
    s_bQuickStart = bQuickStart;
    s_bQuickPlaySession = bQuickStart && !(pszGamemode && pszGamemode[0]);
    s_eQuickPlayScreen = s_Launcher.eScreen;
    s_bAutoLoadProfile = !bQuickStart && Settings().szAutoLoadProfile[0];
    s_Launcher.bPlay = true;
    s_Launcher.bRunning = false;
}

} // namespace LauncherUI
