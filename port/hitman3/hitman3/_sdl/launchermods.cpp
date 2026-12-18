#include "engine/system/_sdl/clisdl.h"
#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "hitman3/hitman3/_sdl/launcherartsdl.h"
#include "hitman3/hitman3/_sdl/launchermodelsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/userfiles.h"
#include "hitman3/levelcontrol/levellinking.h"

namespace LauncherUI {

int32 FindActiveGamemodeModIndex()
{
    const SModInfo *pMode = ModManagerActiveGamemodeMod();
    if (!pMode)
        return -1;
    const int32 lCount = ModManagerCount();
    for (int32 i = 0; i < lCount; i++) {
        if (ModManagerGet(i) == pMode)
            return i;
    }
    return -1;
}

bool HasCardSettings(const SModInfo *pMod)
{
    if (!pMod)
        return false;
    for (int32 s = 0; s < pMod->lSettingCount; s++) {
        if (!pMod->aSettings[s].szTab[0])
            return true;
    }
    return false;
}

// Whether an installed mod has a setting its page shows.
static bool ModHasPageSettings(int32 lMod)
{
    const SModInfo *pMod = ModManagerGet(lMod);
    if (!pMod || pMod->bBuiltin || pMod->bError)
        return false;
    for (int32 s = 0; s < pMod->lSettingCount; s++) {
        if (!pMod->aSettings[s].bHidden)
            return true;
    }
    return false;
}

void OpenModPage(int32 lMod)
{
    const SModInfo *pMod = ModManagerGet(lMod);
    if (!pMod)
        return;
    nav.lModsListFocus = nav.alFocus[LAUNCHER_SCREEN_MODS];
    nav.alFocus[LAUNCHER_SCREEN_MODS] = 0;
    SDL_strlcpy(nav.szModPageId, pMod->szId, sizeof(nav.szModPageId));
    SDL_snprintf(nav.szModPageTitle, sizeof(nav.szModPageTitle), "MODS  \xC2\xB7  %s", Upper(pMod->szName));
    s_Page.bScrollToFocus = true;
}

// An installed mod's own page: its on/off switch, then its settings under
// their groups' headings (SETTINGS for those without one).
static void DrawModPage(int32 lMod, float fListBottom)
{
    const SModInfo *pMod = ModManagerGet(lMod);
    BeginPage(LAUNCHER_SCREEN_MODS);
    nav.lSelectedMod = lMod;
    const float fListHeight = SDL_max(fListBottom - ImGui::GetCursorScreenPos().y, Scaled(120.0f));
    BeginScrollList("ModPage", fListHeight);
    bool bEnabled = pMod->bEnabled;
    if (ToggleRow("Enabled", "Turn this mod on or off.", &bEnabled, !ModManagerSafeMode()))
        ModManagerToggle(lMod);
    const char *pszGroup = 0;
    for (int32 s = 0; s < pMod->lSettingCount; s++) {
        if (!ModManagerSettingVisible(lMod, s))
            continue;
        const char *pszThis = pMod->aSettings[s].szGroup[0] ? pMod->aSettings[s].szGroup : "SETTINGS";
        if (!pszGroup || SDL_strcasecmp(pszGroup, pszThis) != 0) {
            GroupLabel(Upper(pszThis));
            pszGroup = pszThis;
        }
        ModSettingRow(lMod, s, pMod->szDescription);
    }
    ImGui::Dummy(ImVec2(0.0f, Scaled(16.0f)));
    EndScrollList();
    EndPage(LAUNCHER_SCREEN_MODS);
}

void DrawModsPage(float fListBottom)
{
    if (nav.szModPageId[0]) {
        for (int32 i = 0; i < ModManagerCount(); i++) {
            const SModInfo *pMod = ModManagerGet(i);
            if (pMod && !pMod->bBuiltin && !pMod->bError && SDL_strcmp(pMod->szId, nav.szModPageId) == 0) {
                DrawModPage(i, fListBottom);
                return;
            }
        }
        // The mod went away (a refresh): back to the list.
        nav.szModPageId[0] = 0;
        nav.alFocus[LAUNCHER_SCREEN_MODS] = nav.lModsListFocus;
    }
    BeginPage(LAUNCHER_SCREEN_MODS);
    nav.lSelectedMod = -1;
    int32 lOpenMod = -1;
    SDL_strlcpy(nav.szFocusModId, nav.szPendingFocusModId, sizeof(nav.szFocusModId));
    nav.szPendingFocusModId[0] = 0;
    const int32 lModeChoices = ModManagerGamemodeChoiceCount();
    if (lModeChoices > 1) {
        static char s_aszModes[MOD_MAX_COUNT][64];
        const char *apszModes[MOD_MAX_COUNT];
        const int32 lCap = SDL_min(lModeChoices, static_cast<int32>(MOD_MAX_COUNT));
        for (int32 i = 0; i < lCap; i++) {
            SDL_strlcpy(s_aszModes[i], Upper(ModManagerGamemodeChoiceTitle(i)), sizeof(s_aszModes[i]));
            apszModes[i] = s_aszModes[i];
        }
        int32 lMode = ModManagerActiveGamemodeChoice();
        if (ChoiceRow("Active gamemode", "Select Campaign, a built-in gamemode, or an enabled gamemode mod. Only one gamemode runs at a time.", &lMode, lCap, apszModes))
            ModManagerSetActiveGamemodeChoice(lMode);
    }
    const float fListHeight = SDL_max(fListBottom - ImGui::GetCursorScreenPos().y, Scaled(120.0f));
    BeginScrollList("Mods", fListHeight);
    const int32 lModCount = ModManagerCount();
    // Settings of an active built-in gamemode.
    for (int32 i = 0; i < lModCount; i++) {
        const SModInfo *pMod = ModManagerGet(i);
        if (!pMod || !pMod->bBuiltin || !pMod->bHasGamemode || !pMod->bActive || !HasCardSettings(pMod))
            continue;
        char szHeader[128];
        SDL_snprintf(szHeader, sizeof(szHeader), "GAMEMODE  \xC2\xB7  %s", Upper(pMod->szName));
        GroupLabel(szHeader);
        for (int32 s = 0; s < pMod->lSettingCount; s++) {
            if (pMod->aSettings[s].szTab[0] || !ModManagerSettingVisible(i, s))
                continue;
            const int32 lSetRow = s_Page.lCount;
            ModSettingRow(i, s, pMod->szDescription);
            if (s_Page.lFocus == lSetRow)
                nav.lSelectedMod = i;
        }
    }
    if (ModManagerUserCount() == 0) {
        GroupLabel("INSTALLED MODS");
        ImGui::Dummy(ImVec2(0.0f, Scaled(14.0f)));
        ImGui::SetCursorPosX(Scaled(18.0f));
        ImGui::PushFont(0, MenuSize(17.5f, 25.0f));
        ImGui::PushTextWrapPos(s_Page.fRowWidth - Scaled(18.0f));
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(COLOR_MUTED), "No mods found. Drop .zip archives or mod folders into the mods folder.");
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    } else {
        GroupLabel("INSTALLED MODS");
        for (int32 i = 0; i < lModCount; i++) {
            const SModInfo *pMod = ModManagerGet(i);
            if (!pMod || pMod->bBuiltin)
                continue;
            const int32 lRowIndex = s_Page.lCount;
            bool bEnabled = pMod->bEnabled;
            char szLabel[128];
            if (pMod->bHasGamemode)
                SDL_snprintf(szLabel, sizeof(szLabel), "%s  [MODE]", pMod->szName);
            else
                SDL_strlcpy(szLabel, pMod->szName, sizeof(szLabel));
            const char *pszHelp = pMod->szDescription[0] ? pMod->szDescription : "Toggle this mod on or off. Use Q / E (or LB / RB) to change load order.";
            if (pMod->bError)
                ActionRow(szLabel, pMod->szWarning, "ERROR");
            else if (ToggleRow(szLabel, pszHelp, &bEnabled, !ModManagerSafeMode()) && ModManagerToggle(i)) {
                // Enabling a gamemode mod can add the Active gamemode row
                // above the list: the focus stays on the mod.
                SDL_strlcpy(nav.szPendingFocusModId, pMod->szId, sizeof(nav.szPendingFocusModId));
            }
            // The focus follows a mod that Q/E moved or that was toggled.
            if (nav.szFocusModId[0] && SDL_strcmp(pMod->szId, nav.szFocusModId) == 0) {
                s_Page.lFocus = lRowIndex;
                s_Page.bScrollToFocus = true;
                nav.szFocusModId[0] = 0;
            }
            if (s_Page.lFocus == lRowIndex) {
                nav.lSelectedMod = i;
                char szId[64];
                SDL_strlcpy(szId, pMod->szId, sizeof(szId));
                if ((s_Input.bTabPrev && i > 0 && ModManagerMoveUp(i)) || (s_Input.bTabNext && i + 1 < lModCount && ModManagerMoveDown(i)))
                    SDL_strlcpy(nav.szPendingFocusModId, szId, sizeof(nav.szPendingFocusModId));
            }
            // The mod's settings are on its own page.
            pMod = ModManagerGet(i);
            if (pMod && ModHasPageSettings(i)) {
                const int32 lSettingsRow = s_Page.lCount;
                char szSettings[160];
                SDL_snprintf(szSettings, sizeof(szSettings), "%s settings", pMod->szName);
                if (ActionRow(szSettings, "Open this mod's settings.", 0))
                    lOpenMod = i;
                if (s_Page.lFocus == lSettingsRow)
                    nav.lSelectedMod = i;
            }
        }
    }
    ImGui::Dummy(ImVec2(0.0f, Scaled(16.0f)));
    EndScrollList();
    EndPage(LAUNCHER_SCREEN_MODS);
    if (lOpenMod >= 0)
        OpenModPage(lOpenMod);
}

// A phone sidebar can wrap the category, author and status onto several lines.
static float SidebarLine(ImDrawList *pDraw, const ImVec2 &Pos, float fWidth, const char *pszText, ImU32 lColor, float fSize, float fAdvance,
    float fTrack = 0.0f)
{
    if (s_Page.bPhoneMenu) {
        const float fPhoneSize = Scaled(fTrack ? 21.0f : 24.0f);
        pDraw->AddText(BoldFont(), fPhoneSize, Pos, lColor, pszText, 0, fWidth);
        return BoldFont()->CalcTextSizeA(fPhoneSize, FLT_MAX, fWidth, pszText).y + Scaled(8.0f);
    }
    if (fTrack)
        TrackedTextAt(pDraw, Scaled(fSize), Pos, lColor, pszText, Scaled(fTrack), WEIGHT_BOLD);
    else
        StyledTextAt(pDraw, Scaled(fSize), Pos, lColor, pszText, WEIGHT_BOLD);
    return Scaled(fAdvance);
}

float DrawModCard(const ImVec2 &Min, float fWidth)
{
    const SModInfo *pMod = nav.lSelectedMod >= 0 ? ModManagerGet(nav.lSelectedMod) : 0;
    if (!pMod) {
        char szFolder[USER_FILE_MAX_PATH];
        ModManagerModsFolder(szFolder, sizeof(szFolder));
        char szSummary[512];
        SDL_snprintf(szSummary, sizeof(szSummary),
            "%s\n\nMods folder:\n%s\n\nHot-reload unpacked mods in game with F6.",
            s_Page.pszHelp ? s_Page.pszHelp : "Manage Lua gameplay, HUD, and asset mods.", szFolder);
        return DrawHelpCard(Min, fWidth, "MODS", szSummary);
    }
    // The phone footer runs under this column. Avoid repeating the same paragraph.
    if (s_Page.bPhoneMenu && (s_Page.pszHelp == pMod->szDescription || s_Page.pszHelp == pMod->szWarning))
        s_Page.pszHelp = 0;
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    float y = Min.y;

    int32 lUserOrder = 0;
    for (int32 i = 0; i <= nav.lSelectedMod; i++) {
        const SModInfo *pIt = ModManagerGet(i);
        if (pIt && !pIt->bBuiltin)
            lUserOrder++;
    }
    char szBadge[96];
    const char *pszSource = pMod->bBundled ? "INCLUDED" : (pMod->bArchive ? "ZIP" : "FOLDER");
    if (pMod->bBuiltin)
        SDL_snprintf(szBadge, sizeof(szBadge), "%s  \xC2\xB7  BUILT-IN", ModCategoryName(pMod->eCategory));
    else
        SDL_snprintf(szBadge, sizeof(szBadge), "%s  \xC2\xB7  ORDER #%d  \xC2\xB7  %s",
            ModCategoryName(pMod->eCategory), lUserOrder, pszSource);
    y += SidebarLine(pDraw, ImVec2(Min.x, y), fWidth, szBadge, COLOR_RED, 13.0f, 26.0f, 2.0f);

    const char *pszName = Upper(pMod->szName);
    const float fTitle = Scaled(28.0f);
    const ImVec2 TitleSize = HeavyFont()->CalcTextSizeA(fTitle, FLT_MAX, fWidth, pszName);
    pDraw->AddText(HeavyFont(), fTitle, ImVec2(Min.x, y), COLOR_TEXT, pszName, 0, fWidth);
    y += TitleSize.y + Scaled(12.0f);

    char szLine[160];
    const char *pszSeparator = s_Page.bPhoneMenu ? "\n" : "  \xC2\xB7  ";
    SDL_snprintf(szLine, sizeof(szLine), "Version %s%sby %s", pMod->szVersion, pszSeparator, pMod->szAuthor);
    y += SidebarLine(pDraw, ImVec2(Min.x, y), fWidth, szLine, COLOR_BODY, 16.5f, 26.0f);

    const bool bSelected = pMod->bEnabled && (!pMod->bHasGamemode || SDL_strcasecmp(pMod->szGamemodeId, ModManagerSelectedGamemodeId()) == 0);
    const char *pszState = pMod->bError ? "NOT LOADED"
        : ModManagerIsModActive(pMod)   ? "ACTIVE"
        : bSelected                     ? "ENABLED, NOT LOADED"
                                        : (pMod->bHasGamemode && pMod->bEnabled ? "ENABLED (SELECT IN GAMEMODE)" : "DISABLED");
    SDL_snprintf(szLine, sizeof(szLine), "%s%s%s", pszState, pszSeparator, pMod->szId);
    y += SidebarLine(pDraw, ImVec2(Min.x, y), fWidth, szLine, ModManagerIsModActive(pMod) ? s_pPalette->lModActive : COLOR_MUTED, 14.5f, 28.0f);

    pDraw->AddLine(ImVec2(Min.x, y), ImVec2(Min.x + fWidth, y), COLOR_RULE, 1.0f);
    y += Scaled(18.0f);

    const char *pszDesc = pMod->szDescription[0] ? pMod->szDescription : "No description provided.";
    const float fBody = MenuSize(17.0f, 24.0f);
    const ImVec2 DescSize = BodyFont()->CalcTextSizeA(fBody, FLT_MAX, fWidth, pszDesc);
    pDraw->AddText(BodyFont(), fBody, ImVec2(Min.x, y), COLOR_BODY, pszDesc, 0, fWidth);
    y += DescSize.y + Scaled(18.0f);

    if (pMod->szWarning[0]) {
        const float fWarnFont = MenuSize(15.5f, 23.0f);
        const float fWarnWrap = fWidth - Scaled(20.0f);
        const float fWarnH = BodyFont()->CalcTextSizeA(fWarnFont, FLT_MAX, fWarnWrap, pMod->szWarning).y;
        pDraw->AddRectFilled(ImVec2(Min.x, y), ImVec2(Min.x + fWidth, y + fWarnH + Scaled(16.0f)), COLOR_RED);
        pDraw->AddText(BodyFont(), fWarnFont, ImVec2(Min.x + Scaled(10.0f), y + Scaled(8.0f)), COLOR_ON_RED, pMod->szWarning, 0, fWarnWrap);
        y += fWarnH + Scaled(16.0f);
    }
    return y - Min.y;
}

void DrawContractsPage(float fListBottom)
{
    BeginPage(LAUNCHER_SCREEN_CONTRACTS);
    const float fListHeight = SDL_max(fListBottom - ImGui::GetCursorScreenPos().y, Scaled(120.0f));
    BeginScrollList("Contracts", fListHeight);
    const int32 lCount = ModContractsCount();
    if (nav.lSelectedContract >= lCount)
        nav.lSelectedContract = lCount > 0 ? 0 : -1;
    GroupLabel("COMMUNITY CONTRACTS");
    if (lCount == 0) {
        ActionRow("No contracts found", "Create contracts in-game via the [F12] Mod Inspector or Contracts mod.", 0);
    } else {
        for (int32 i = 0; i < lCount; i++) {
            const SModContract *pC = ModContractsGet(i);
            if (!pC)
                continue;
            char szRow[128];
            SDL_snprintf(szRow, sizeof(szRow), "%s  [%s]", pC->szTitle, pC->szScene);
            const int32 lRowIdx = s_Page.lCount;
            if (ActionRow(szRow, pC->szBriefing[0] ? pC->szBriefing : "Click to launch this custom contract.", pC->bSuitOnly ? "SUIT ONLY" : "ANY DISGUISE")) {
                ModContractsSetActive(pC->szId);
                StartGame(true);
            }
            if (s_Page.lFocus == lRowIdx)
                nav.lSelectedContract = i;
        }
    }
    GroupLabel("MANAGE");
    if (ActionRow("Refresh contracts", "Reload contract JSON files from your user contracts directory.", 0))
        ModContractsRefresh();
    ImGui::Dummy(ImVec2(0.0f, Scaled(16.0f)));
    EndScrollList();
    EndPage(LAUNCHER_SCREEN_CONTRACTS);
}

float DrawContractCard(const ImVec2 &Min, float fWidth)
{
    const SModContract *pC = nav.lSelectedContract >= 0 ? ModContractsGet(nav.lSelectedContract) : 0;
    if (!pC) {
        return DrawHelpCard(Min, fWidth, "CONTRACTS", "Browse and launch custom Hitman: Blood Money contracts.\n\nCreate new contracts in-game by opening the [F12] Mod Inspector and clicking 'Add to Contract' on any NPC.");
    }
    if (s_Page.bPhoneMenu && s_Page.pszHelp == pC->szBriefing)
        s_Page.pszHelp = 0;
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    float y = Min.y;

    char szMeta[128];
    SDL_snprintf(szMeta, sizeof(szMeta), "CONTRACT  \xC2\xB7  %s  \xC2\xB7  BY %s", pC->szScene, Upper(pC->szAuthor));
    y += SidebarLine(pDraw, ImVec2(Min.x, y), fWidth, szMeta, COLOR_RED, 13.0f, 26.0f, 2.0f);

    const char *pszTitle = Upper(pC->szTitle);
    const float fTitle = Scaled(28.0f);
    const ImVec2 TitleSize = HeavyFont()->CalcTextSizeA(fTitle, FLT_MAX, fWidth, pszTitle);
    pDraw->AddText(HeavyFont(), fTitle, ImVec2(Min.x, y), COLOR_TEXT, pszTitle, 0, fWidth);
    y += TitleSize.y + Scaled(14.0f);

    char szRules[160];
    SDL_snprintf(szRules, sizeof(szRules), "Kill: %s  \xC2\xB7  Disguise: %s", pC->szKillMethod, pC->szDisguise);
    y += SidebarLine(pDraw, ImVec2(Min.x, y), fWidth, szRules, COLOR_BODY, 16.5f, 32.0f);

    y += SidebarLine(pDraw, ImVec2(Min.x, y), fWidth, "TARGETS", COLOR_MUTED, 13.0f, 22.0f, 2.2f);
    for (int32 i = 0; i < pC->lTargetCount; i++) {
        char szT[128];
        SDL_snprintf(szT, sizeof(szT), "\xE2\x80\xA2  %s", pC->aszTargets[i]);
        y += SidebarLine(pDraw, ImVec2(Min.x, y), fWidth, szT, COLOR_TEXT, 17.5f, 25.0f);
    }
    y += Scaled(12.0f);
    pDraw->AddLine(ImVec2(Min.x, y), ImVec2(Min.x + fWidth, y), COLOR_RULE, 1.0f);
    y += Scaled(16.0f);
    const float fBody = MenuSize(17.0f, 24.0f);
    pDraw->AddText(BodyFont(), fBody, ImVec2(Min.x, y), COLOR_BODY, pC->szBriefing, 0, fWidth);
    return y - Min.y + BodyFont()->CalcTextSizeA(fBody, FLT_MAX, fWidth, pC->szBriefing).y;
}

// The Randomiser's page. The main page holds the contract's difficulty, the
// seed, Customise and Start; Customise holds the mod's other settings under
// their groups (Options, with the game's own difficulty; Missions;
// Complications). Start plays the mission the seed names, else a random one of
// the missions enabled, with the Randomiser running, which nothing else
// starts. Quick Play's loadout goes with it, as its Random loadout may replace
// it.
static int32 MenuGamemodeIndex(const SModInfo *pMode)
{
    const int32 lCount = ModManagerCount();
    for (int32 i = 0; pMode && i < lCount; i++) {
        if (ModManagerGet(i) == pMode)
            return i;
    }
    return -1;
}

static int32 FindModSetting(int32 lMod, const char *pszKey)
{
    const int32 lCount = ModManagerSettingCount(lMod);
    for (int32 s = 0; s < lCount; s++) {
        const SModSettingDef *pDef = ModManagerSettingGet(lMod, s);
        if (pDef && SDL_strcmp(pDef->szKey, pszKey) == 0)
            return s;
    }
    return -1;
}

// The main missions the Randomiser plays: A Vintage Year to Amendment XXV,
// not Death of a Showman or Requiem.
static bool IsRandomiserMission(int32 lMission)
{
    return lMission >= LEVEL_M01 && lMission <= LEVEL_M12;
}

// The mission of a "mission_M05" setting, or -1.
static int32 RandomiserSettingMission(const SModSettingDef *pDef)
{
    if (!pDef || SDL_strncmp(pDef->szKey, "mission_", 8) != 0)
        return -1;
    const int32 lMission = CliResolveMissionIndex(pDef->szKey + 8);
    return IsRandomiserMission(lMission) ? lMission : -1;
}

// The missions Play can pick: those whose "mission_<scene>" setting is on.
static int32 RandomiserEnabledMissions(int32 lMod, int32 *plMissions)
{
    int32 lCount = 0;
    const int32 lSettings = ModManagerSettingCount(lMod);
    for (int32 s = 0; s < lSettings; s++) {
        const SModSettingDef *pDef = ModManagerSettingGet(lMod, s);
        const int32 lMission = RandomiserSettingMission(pDef);
        if (lMission >= 0 && pDef->bValueBool && lCount < CAMPAIGN_LEVEL_COUNT)
            plMissions[lCount++] = lMission;
    }
    return lCount;
}

// The mission the seed names (its "BM-M05-" part): -1 with no code, -2 for
// a code that names no mission the Randomiser plays. The mod checks the rest.
static int32 RandomiserCodeMission(int32 lMod)
{
    const int32 lSeed = FindModSetting(lMod, "seed");
    const SModSettingDef *pDef = lSeed >= 0 ? ModManagerSettingGet(lMod, lSeed) : 0;
    char szCode[MOD_SETTING_STRING_MAX + 1];
    int32 lLength = 0;
    for (const char *p = pDef ? pDef->szValueStr : ""; *p && lLength < MOD_SETTING_STRING_MAX; p++) {
        if (!SDL_isspace(static_cast<unsigned char>(*p)))
            szCode[lLength++] = static_cast<char>(SDL_toupper(static_cast<unsigned char>(*p)));
    }
    szCode[lLength] = 0;
    if (!lLength)
        return -1;
    if (lLength < 7 || SDL_strncmp(szCode, "BM-", 3) != 0 || szCode[6] != '-')
        return -2;
    const char szScene[4] = { szCode[3], szCode[4], szCode[5], 0 };
    const int32 lMission = CliResolveMissionIndex(szScene);
    return IsRandomiserMission(lMission) ? lMission : -2;
}

// The page's Start: the mission the seed names, else a random one of those
// enabled, with the Randomiser running. False when there is none to start.
bool StartRandomiser(bool bSave)
{
    const SModInfo *pMode = ModManagerMenuGamemode();
    const int32 lMod = MenuGamemodeIndex(pMode);
    if (lMod < 0 || !CanPlay())
        return false;
    int32 alMissions[CAMPAIGN_LEVEL_COUNT];
    const int32 lEnabled = RandomiserEnabledMissions(lMod, alMissions);
    const int32 lCodeMission = RandomiserCodeMission(lMod);
    if (lCodeMission == -2 || (lCodeMission == -1 && lEnabled == 0))
        return false;
    s_iMission = lCodeMission >= 0 ? lCodeMission : alMissions[SDL_rand(lEnabled)];
    ModContractsSetActive("");
    if (bSave)
        ModManagerSave();
    StartGame(true, pMode->szGamemodeId);
    return true;
}

static void OpenRandomiserCustomise()
{
    nav.lRandomiserMainFocus = nav.alFocus[LAUNCHER_SCREEN_RANDOMISER];
    nav.alFocus[LAUNCHER_SCREEN_RANDOMISER] = 0;
    nav.bRandomiserCustomise = true;
    s_Page.bScrollToFocus = true;
}

// Whether Start on the Randomiser's main page can start: a valid seed, or an
// enabled mission to pick from.
bool RandomiserCanStart()
{
    const SModInfo *pMode = ModManagerMenuGamemode();
    const int32 lMod = MenuGamemodeIndex(pMode);
    if (lMod < 0 || !CanPlay())
        return false;
    int32 alMissions[CAMPAIGN_LEVEL_COUNT];
    const int32 lCodeMission = RandomiserCodeMission(lMod);
    return lCodeMission >= 0 || (lCodeMission == -1 && RandomiserEnabledMissions(lMod, alMissions) > 0);
}

// Quick Play's START MISSION bar as a page row: an ink bar whose type turns
// white on red as the focus cursor passes behind it, with an optional muted
// caption under it.
static bool StartMissionRow(const char *pszHelp, const char *pszCaption, bool bEnabled)
{
    ImGui::Dummy(ImVec2(0.0f, Scaled(22.0f)));
    const SRow Row = BeginRow("", pszHelp, Scaled(62.0f), SettingFontSize(), bEnabled);
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fCover = FocusItemCoverage(Row.Min, Row.Max, Row.bFocused);
    const ImU32 lFill = bEnabled ? COLOR_TEXT : COLOR_TRACK;
    pDraw->AddRectFilled(Row.Min, Row.Max, WithAlpha(lFill, static_cast<int32>(255.0f * (1.0f - fCover))));
    const char *pszStart = "START MISSION";
    const float fSize = MenuSize(19.0f, 28.0f);
    const float fTrack = Scaled(3.2f);
    const float w = TrackedTextWidth(fSize, pszStart, fTrack);
    const float fCentreY = (Row.Min.y + Row.Max.y) * 0.5f;
    TrackedTextAt(pDraw, fSize, ImVec2((Row.Min.x + Row.Max.x - w) * 0.5f, fCentreY - fSize * 0.55f),
        LerpColor(COLOR_ON_INK, COLOR_ON_RED, fCover), pszStart, fTrack, WEIGHT_BOLD);
    if (pszCaption && pszCaption[0]) {
        const float fCaption = MenuSize(13.5f, 22.0f);
        const float fCaptionTrack = Scaled(2.4f);
        const float fCaptionW = TrackedTextWidth(fCaption, pszCaption, fCaptionTrack);
        TrackedTextAt(pDraw, fCaption, ImVec2((Row.Min.x + Row.Max.x - fCaptionW) * 0.5f, Row.Max.y + Scaled(12.0f)), COLOR_MUTED,
            pszCaption, fCaptionTrack, WEIGHT_BOLD);
        ImGui::Dummy(ImVec2(0.0f, Scaled(12.0f) + fCaption * 1.3f));
    }
    return Row.bEnabled && (Row.bClicked || (Row.bFocused && s_Input.bAccept));
}

// The main page: the contract's difficulty, the seed, Customise and Start.
static void DrawRandomiserMain(int32 lMod, const SModInfo *pMode)
{
    const int32 lDifficultySetting = FindModSetting(lMod, "difficulty");
    if (lDifficultySetting >= 0 && ModManagerSettingVisible(lMod, lDifficultySetting))
        ModSettingRow(lMod, lDifficultySetting, pMode->szDescription);
    const int32 lSeedSetting = FindModSetting(lMod, "seed");
    if (lSeedSetting >= 0 && ModManagerSettingVisible(lMod, lSeedSetting))
        ModSettingRow(lMod, lSeedSetting, pMode->szDescription);
    if (ActionRow("Customise", "The options, the missions a contract can be on, and the complications new contracts can have.", 0))
        OpenRandomiserCustomise();

    int32 alMissions[CAMPAIGN_LEVEL_COUNT];
    const int32 lEnabled = RandomiserEnabledMissions(lMod, alMissions);
    const int32 lCodeMission = RandomiserCodeMission(lMod);
    char szCaption[96] = "";
    if (lCodeMission >= 0)
        SDL_snprintf(szCaption, sizeof(szCaption), "SEED PLAYS %s", Upper(s_MissionNames[lCodeMission]));
    else if (lCodeMission == -2)
        SDL_strlcpy(szCaption, "CHECK THE SEED", sizeof(szCaption));
    else if (lEnabled == 0)
        SDL_strlcpy(szCaption, "NO MISSIONS ENABLED", sizeof(szCaption));
    const bool bCanStart = CanPlay() && (lCodeMission >= 0 || (lCodeMission == -1 && lEnabled > 0));
    if (StartMissionRow("Start a new contract on a random enabled mission, or the contract the seed names.", szCaption, bCanStart) ||
        (s_Input.bStart && bCanStart))
        StartRandomiser(true);
}

// Customise: the mod's grouped settings (Options, with the game's own
// difficulty; Missions; Complications), in the order their groups first come.
static void DrawRandomiserCustomise(int32 lMod, const SModInfo *pMode)
{
    const char *apszGroups[MOD_MAX_SETTINGS];
    int32 lGroups = 0;
    for (int32 s = 0; s < pMode->lSettingCount; s++) {
        const char *pszGroup = pMode->aSettings[s].szGroup;
        bool bKnown = !pszGroup[0];
        for (int32 g = 0; g < lGroups && !bKnown; g++)
            bKnown = SDL_strcasecmp(apszGroups[g], pszGroup) == 0;
        if (!bKnown)
            apszGroups[lGroups++] = pszGroup;
    }
    for (int32 g = 0; g < lGroups; g++) {
        GroupLabel(Upper(apszGroups[g]));
        for (int32 s = 0; s < pMode->lSettingCount; s++) {
            if (SDL_strcasecmp(pMode->aSettings[s].szGroup, apszGroups[g]) != 0 || !ModManagerSettingVisible(lMod, s))
                continue;
            ModSettingRow(lMod, s, pMode->szDescription);
        }
        if (SDL_strcasecmp(apszGroups[g], "Options") == 0) {
            int32 lDifficulty = s_iDifficulty;
            if (ChoiceRow("Game difficulty", "The game's own difficulty, as in Quick Play.", &lDifficulty,
                    static_cast<int32>(IM_ARRAYSIZE(s_Difficulties)), s_Difficulties)) {
                s_iDifficulty = lDifficulty;
                Settings().lLastDifficulty = lDifficulty;
            }
        }
    }
}

void DrawRandomiserPage(float fListBottom)
{
    EnsureQuickArt();
    BeginPage(LAUNCHER_SCREEN_RANDOMISER);
    const float fListHeight = SDL_max(fListBottom - ImGui::GetCursorScreenPos().y, Scaled(120.0f));
    BeginScrollList("Randomiser", fListHeight);
    const SModInfo *pMode = ModManagerMenuGamemode();
    const int32 lMod = MenuGamemodeIndex(pMode);
    if (lMod >= 0 && nav.bRandomiserCustomise)
        DrawRandomiserCustomise(lMod, pMode);
    else if (lMod >= 0)
        DrawRandomiserMain(lMod, pMode);
    ImGui::Dummy(ImVec2(0.0f, Scaled(16.0f)));
    EndScrollList();
    EndPage(LAUNCHER_SCREEN_RANDOMISER);
}

// What the page does.
float DrawRandomiserCard(const ImVec2 &Min, float fWidth)
{
    if (nav.bRandomiserCustomise) {
        return DrawHelpCard(Min, fWidth, "CUSTOMISE",
            "Options change how each contract plays.\n\n"
            "Start picks a random mission among those enabled under Missions, and new contracts draw their "
            "complications from those enabled under Complications.\n\n"
            "A seed keeps its own complications, so a shared seed plays the same whatever is disabled here.");
    }
    return DrawHelpCard(Min, fWidth, "RANDOMISER",
        "Start plays a random mission with new targets, kill conditions and complications.\n\n"
        "Every contract has a seed, shown in the dossier and in its report. Type one in Seed to play that "
        "contract again, or share it so others can race it.\n\n"
        "Customise sets the options and which missions and complications can come up.");
}

static bool LuaCard(const SModJson *pRow, float fHeight)
{
    const char *pszLabel = ModJsonString(pRow, "label", "");
    const char *pszValue = ModJsonString(pRow, "value", "");
    const char *pszDetail = ModJsonString(pRow, "detail", "");
    const char *pszModel = ModJsonString(pRow, "model", "");
    const char *pszLevel = ModJsonString(pRow, "image", "");
    const bool bEnabled = ModJsonBool(pRow, "enabled", true);
    SRow Row = BeginRow("", ModJsonString(pRow, "help", ""), fHeight, Scaled(18), bEnabled);
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fPad = Scaled(12);
    float x = Row.Min.x + fPad;
    const float y = (Row.Min.y + Row.Max.y) * 0.5f;
    pDraw->PushClipRect(Row.Min, Row.Max, true);
    if (pszLevel[0] || pszModel[0]) {
        EnsureQuickArt();
        const float w = SDL_min(Scaled(132), s_Page.fRowWidth * (s_Page.bPhoneMenu ? 0.25f : 0.32f));
        SLauncherImage Image;
        const int32 lMission = pszLevel[0] ? CliResolveMissionIndex(pszLevel) : -1;
        if (lMission >= 0 && LauncherArtMission(lMission, &Image)) {
            DrawCover(pDraw, Image, ImVec2(x, Row.Min.y + Scaled(6)), ImVec2(x + w, Row.Max.y - Scaled(6)), 0.42f, IM_COL32_WHITE);
            x += w + fPad;
        } else if (pszModel[0] && DrawWeaponPicture(pDraw, pszModel, 0, Row.bFocused, ImVec2(x + w * 0.5f, y), w, fHeight - fPad, IM_COL32_WHITE)) {
            x += w + fPad;
        }
    }
    const ImU32 lColor = !bEnabled ? COLOR_DISABLED : Row.bFocused ? COLOR_ON_RED
                                                                   : COLOR_LABEL;
    const ImU32 lDetail = Row.bFocused ? COLOR_ON_RED : COLOR_MUTED;
    // On phones the exit count shares the title line. Give the payout and
    // bonus the full width underneath, including space for a second line.
    const float fWidth = Row.Max.x - x - fPad;
    const float fBody = MenuSize(16.0f, 24.0f);
    const float fDetailMaxW = fWidth * 0.4f;
    const float fDetailW = SDL_min(TextSize(BodyFont(), fBody, pszDetail).x, s_Page.bPhoneMenu ? fDetailMaxW : FLT_MAX);
    const float fLabelW = s_Page.bPhoneMenu && pszDetail[0] ? fWidth - fDetailW - fPad : fWidth;
    const float fLabel = MenuSize(19.0f, 28.0f);
    const float fFont = fLabel * SDL_clamp(fLabelW / SDL_max(1.0f, TextSize(BoldFont(), fLabel, pszLabel).x), s_Page.bPhoneMenu ? 0.85f : 0.7f, 1.0f);
    float fTextY = y - Scaled(pszValue[0] || pszDetail[0] ? 22 : 10);
    float fValueY = y + Scaled(3);
    if (s_Page.bPhoneMenu) {
        pszValue = EllipsizeLines(BodyFont(), fBody, pszValue, fWidth, 2);
        const float fValueH = pszValue[0] ? BodyFont()->CalcTextSizeA(fBody, FLT_MAX, fWidth, pszValue).y + Scaled(4) : 0.0f;
        fTextY = y - (fFont + fValueH) * 0.5f;
        fValueY = fTextY + fFont + Scaled(4);
    }
    const char *pszShown = s_Page.bPhoneMenu ? Ellipsize(BoldFont(), fFont, pszLabel, fLabelW) : pszLabel;
    StyledTextAt(pDraw, fFont, ImVec2(x, fTextY), lColor, pszShown, WEIGHT_BOLD);
    if (pszValue[0])
        pDraw->AddText(BodyFont(), fBody, ImVec2(x, fValueY), lDetail, pszValue, 0, s_Page.bPhoneMenu ? fWidth : 0.0f);
    if (pszDetail[0]) {
        const float fDetailY = s_Page.bPhoneMenu ? fTextY + (fFont - fBody) * 0.5f : y - Scaled(9);
        if (s_Page.bPhoneMenu)
            pszDetail = Ellipsize(BodyFont(), fBody, pszDetail, fDetailMaxW);
        TextAt(pDraw, BodyFont(), fBody, ImVec2(Row.Max.x - fDetailW - fPad, fDetailY), lDetail, pszDetail);
    }
    if (ModJsonBool(pRow, "selected", false))
        pDraw->AddRectFilled(Row.Min, ImVec2(Row.Min.x + Scaled(4), Row.Max.y), COLOR_RED);
    if (Row.bFocused)
        SDL_strlcpy(s_Page.szFocusLabel, pszLabel, sizeof(s_Page.szFocusLabel));
    pDraw->PopClipRect();
    return Row.bClicked || (Row.bFocused && s_Input.bAccept);
}

void DrawLuaPage(float fListBottom)
{
    BeginPage(LAUNCHER_SCREEN_LUA);
    BeginScrollList("LuaPage", SDL_max(fListBottom - ImGui::GetCursorScreenPos().y, Scaled(120.0f)));
    const SModInfo *pOpen = 0;
    const char *pszAction = 0;
    const SModJson *pRows = ModJsonGet(nav.pLuaPage, "rows");
    const SModJson *pConfirm = 0;
    bool bCancel = false;
    if (nav.pConfirmRow) {
        GroupLabel(ModJsonString(nav.pConfirmRow, "confirm", "Confirm selection"));
        bCancel = ActionRow("Cancel", "", 0);
        if (ActionRow(ModJsonString(nav.pConfirmRow, "label", "Confirm"), "", ModJsonString(nav.pConfirmRow, "value", 0)))
            pszAction = ModJsonString(nav.pConfirmRow, "action", "");
    } else if (!nav.pPageMod) {
        for (int32 i = 0; i < ModManagerCount(); i++) {
            const SModInfo *pMod = ModManagerLauncherMode(i);
            if (pMod && ActionRow(pMod->szGamemodeTitle, pMod->szGamemodeSubtitle, 0))
                pOpen = pMod;
        }
    } else if (pRows && pRows->eType == MOD_JSON_ARRAY) {
        const double dProgress = ModJsonNumber(nav.pLuaPage, "progress", -1);
        if (dProgress >= 0) {
            ImVec2 Min = ImGui::GetCursorScreenPos();
            ImDrawList *pDraw = ImGui::GetWindowDrawList();
            pDraw->AddRectFilled(Min, ImVec2(Min.x + s_Page.fRowWidth, Min.y + Scaled(5)), COLOR_TRACK);
            pDraw->AddRectFilled(Min, ImVec2(Min.x + s_Page.fRowWidth * SDL_min(1.0, dProgress), Min.y + Scaled(5)), COLOR_RED);
            ImGui::Dummy(ImVec2(s_Page.fRowWidth, Scaled(12)));
        }
        int32 lColumn = 0;
        int32 lGrid = 1;
        for (uint32 i = 0; i < pRows->lCount && i < PAGE_MAX_ROWS; i++) {
            const SModJson *pRow = pRows->ppItems[i];
            const char *pszLabel = ModJsonString(pRow, "label", "");
            const char *pszValue = ModJsonString(pRow, "value", 0);
            const char *pszId = ModJsonString(pRow, "action", "");
            const int32 lColumns = static_cast<int32>(SDL_clamp(ModJsonNumber(pRow, "columns", 1), 1.0, s_Page.bPhoneMenu ? 2.0 : 4.0));
            if (!pszId[0]) {
                lColumn = 0;
                if (pszValue)
                    InfoRow(pszLabel, pszValue);
                else
                    GroupLabel(pszLabel);
            } else {
                if (lColumns != lGrid)
                    lColumn = 0;
                lGrid = lColumns;
                const float fWidth = s_Page.fRowWidth;
                const float fGap = Scaled(8);
                if (lColumn)
                    ImGui::SameLine(0, fGap);
                s_Page.fRowWidth = (fWidth - fGap * (lGrid - 1)) / lGrid;
                const bool bTab = ModJsonBool(pRow, "tab", false);
                const bool bCard = lGrid > 1 || ModJsonGet(pRow, "model") || ModJsonGet(pRow, "image") || bTab;
                const bool bChosen = bCard ? LuaCard(pRow, bTab ? MenuSize(46, 58) : MenuSize(84, 100)) : ActionRow(pszLabel, ModJsonString(pRow, "help", ""), pszValue, ModJsonBool(pRow, "enabled", true));
                s_Page.fRowWidth = fWidth;
                lColumn = (lColumn + 1) % lGrid;
                if (bChosen) {
                    if (ModJsonString(pRow, "confirm", "")[0])
                        pConfirm = pRow;
                    else
                        pszAction = pszId;
                }
            }
        }
    } else {
        InfoRow("Unable to load menu", "Check the log");
    }
    EndScrollList();
    if (s_Page.lCount > 0)
        s_Page.lFocus = SDL_clamp(s_Page.lFocus, 0, s_Page.lCount - 1);
    if (s_Page.lCount && !s_Page.abEnabled[s_Page.lFocus]) {
        for (int32 i = 1; i <= s_Page.lCount; i++) {
            const int32 lNext = (s_Page.lFocus + i) % s_Page.lCount;
            if (s_Page.abEnabled[lNext]) {
                s_Page.lFocus = lNext;
                s_Page.bScrollToFocus = true;
                break;
            }
        }
    }
    if (s_Input.bLeft || s_Input.bRight) {
        s_Input.bUp = s_Input.bLeft;
        s_Input.bDown = s_Input.bRight;
    }
    EndPage(LAUNCHER_SCREEN_LUA);
    if (bCancel) {
        Back();
        return;
    }
    if (pConfirm) {
        nav.pConfirmRow = pConfirm;
        nav.lConfirmFocus = s_Page.lFocus;
        ResetFocus(LAUNCHER_SCREEN_LUA);
        s_Page.bScrollToFocus = true;
        return;
    }
    if (pOpen)
        ReadLauncherPage(pOpen, 0);
    if (!pszAction)
        return;
    ReadLauncherPage(nav.pPageMod, pszAction);
    const char *pszMission = ModJsonString(nav.pLuaPage, "mission", "");
    if (!pszMission[0] || !CanPlay())
        return;
    const int32 lMission = CliResolveMissionIndex(pszMission);
    if (lMission < 0) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Unknown mission: %s", pszMission);
        return;
    }
    ModManagerSetLaunchGamemode(nav.pPageMod->szGamemodeId);
    if (!ModManagerIsModActive(nav.pPageMod)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot start %s: %s", nav.pPageMod->szId, nav.pPageMod->szWarning);
        ModManagerSetLaunchGamemode("");
        return;
    }
    ModContractsClearActive();
    s_iMission = lMission;
    if (!ModJsonBool(nav.pLuaPage, "quick_loadout", true))
        LoadoutFromText("");
    const double dNotoriety = ModJsonNumber(nav.pLuaPage, "notoriety", s_iNotoriety);
    s_iNotoriety = static_cast<int>(SDL_clamp(dNotoriety, 0.0, 100.0));
    StartGame(true, nav.pPageMod->szGamemodeId);
}

} // namespace LauncherUI
