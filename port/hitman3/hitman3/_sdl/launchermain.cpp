#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "hitman3/hitman3/_sdl/launcherartsdl.h"
#include "hitman3/hitman3/_sdl/launchermodelsdl.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/system/_sdl/webfilesdl.h"
#include "engine/system/_sdl/clisdl.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/userfiles.h"
#include "hitman3/levelcontrol/levellinking.h"

namespace LauncherUI {

void DrawMainEyebrow(const ImVec2 &Origin, const ImVec2 &Area, float fMargin)
{
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fSize = Scaled(19.0f);
    const float fY = Origin.y + SDL_max(Area.y * 0.088f, Scaled(44.0f));
    TrackedTextAt(pDraw, fSize, ImVec2(Origin.x + fMargin, fY), COLOR_TEXT, "OPEN BLOOD MONEY", Scaled(3.4f), WEIGHT_BOLD);
}

struct SMainMenuItem {
    char szLabel[64];
    const char *pszHelp;
    bool bEnabled;
    int32 lAction;
};

enum EMainMenuAction {
    MAIN_ACT_PLAY = 0,
    MAIN_ACT_MISSIONS,
    MAIN_ACT_RANDOMISER,
    MAIN_ACT_LUA,
    MAIN_ACT_CONTRACTS,
    MAIN_ACT_MODS,
    MAIN_ACT_SETTINGS,
    MAIN_ACT_QUIT
};

void DrawMainScreen()
{
    BeginPage(LAUNCHER_SCREEN_MAIN);
    const bool bReady = CanPlay();
    const bool bContracts = ModManagerContractsEnabled();
    const char *pszChoose = "Choose a Blood Money PC installation first.";

    SMainMenuItem aItems[8];
    int32 lItemCount = 0;

    SDL_strlcpy(aItems[lItemCount].szLabel, bReady ? "PLAY" : "SELECT PC DATA", sizeof(aItems[0].szLabel));
    const char *pszPlayHelp = Settings().szAutoLoadProfile[0]
        ? "Load the profile selected in Settings > Gameplay and open the main menu."
        : "Start the game from the title screen, with your profile and saves.";
    aItems[lItemCount].pszHelp = bReady
        ? pszPlayHelp
        : "Choose a ZIP of your Blood Money PC installation (or pick an install folder under Settings -> Files).";
    aItems[lItemCount].bEnabled = true;
    aItems[lItemCount].lAction = MAIN_ACT_PLAY;
    lItemCount++;

    SDL_strlcpy(aItems[lItemCount].szLabel, "QUICK PLAY", sizeof(aItems[0].szLabel));
    aItems[lItemCount].pszHelp = bReady ? "Choose a mission, difficulty and loadout. Start the tutorial through Play." : pszChoose;
    aItems[lItemCount].bEnabled = bReady;
    aItems[lItemCount].lAction = MAIN_ACT_MISSIONS;
    lItemCount++;

    if (const SModInfo *pMenuMode = ModManagerMenuGamemode()) {
        SDL_strlcpy(aItems[lItemCount].szLabel, Upper(pMenuMode->szGamemodeTitle), sizeof(aItems[0].szLabel));
        aItems[lItemCount].pszHelp =
            bReady ? "Pick a mission and play it with new targets, kill conditions and complications, from a code you can share." : pszChoose;
        aItems[lItemCount].bEnabled = bReady;
        aItems[lItemCount].lAction = MAIN_ACT_RANDOMISER;
        lItemCount++;
    }

    const SModInfo *pFirst = 0;
    const int32 lModes = LauncherModeCount(&pFirst);
    if (lModes) {
        SDL_strlcpy(aItems[lItemCount].szLabel, lModes == 1 ? Upper(pFirst->szGamemodeTitle) : "GAME MODES", sizeof(aItems[0].szLabel));
        aItems[lItemCount].pszHelp = !bReady ? pszChoose : lModes == 1 ? pFirst->szGamemodeSubtitle
                                                                       : "Choose a game mode.";
        aItems[lItemCount].bEnabled = bReady;
        aItems[lItemCount].lAction = MAIN_ACT_LUA;
        lItemCount++;
    }

    if (bContracts) {
        const int32 lContracts = ModContractsCount();
        if (lContracts > 0)
            SDL_snprintf(aItems[lItemCount].szLabel, sizeof(aItems[0].szLabel), "CONTRACTS (%d)", lContracts);
        else
            SDL_strlcpy(aItems[lItemCount].szLabel, "CONTRACTS", sizeof(aItems[0].szLabel));
        aItems[lItemCount].pszHelp = bReady ? "Play or manage community custom contracts with custom targets and complications." : pszChoose;
        aItems[lItemCount].bEnabled = bReady;
        aItems[lItemCount].lAction = MAIN_ACT_CONTRACTS;
        lItemCount++;
    }

    const int32 lActiveMods = ModManagerUserActiveCount();
    if (ModManagerSafeMode())
        SDL_strlcpy(aItems[lItemCount].szLabel, "MODS (SAFE)", sizeof(aItems[0].szLabel));
    else if (lActiveMods > 0)
        SDL_snprintf(aItems[lItemCount].szLabel, sizeof(aItems[0].szLabel), "MODS (%d)", lActiveMods);
    else
        SDL_strlcpy(aItems[lItemCount].szLabel, "MODS", sizeof(aItems[0].szLabel));
    aItems[lItemCount].pszHelp = "Enable, disable and reorder installed mods.";
    aItems[lItemCount].bEnabled = true;
    aItems[lItemCount].lAction = MAIN_ACT_MODS;
    lItemCount++;

    SDL_strlcpy(aItems[lItemCount].szLabel, "SETTINGS", sizeof(aItems[0].szLabel));
    aItems[lItemCount].pszHelp = "Display, graphics, audio, gameplay, controls and game files.";
    aItems[lItemCount].bEnabled = true;
    aItems[lItemCount].lAction = MAIN_ACT_SETTINGS;
    lItemCount++;

    SDL_strlcpy(aItems[lItemCount].szLabel, "QUIT", sizeof(aItems[0].szLabel));
    aItems[lItemCount].pszHelp = "Close the launcher.";
    aItems[lItemCount].bEnabled = true;
    aItems[lItemCount].lAction = MAIN_ACT_QUIT;
    lItemCount++;

    // Smaller as the menu grows, to keep clear of the footer.
    float fFontSize = Scaled(92.0f);
    float fStride = Scaled(96.0f);
    if (lItemCount > 7) {
        fFontSize = Scaled(61.0f);
        fStride = Scaled(66.0f);
    } else if (lItemCount > 6) {
        fFontSize = Scaled(70.0f);
        fStride = Scaled(76.0f);
    } else if (lItemCount > 5) {
        fFontSize = Scaled(78.0f);
        fStride = Scaled(84.0f);
    }
    const float fPadX = Scaled(22.0f);
    const float fPadY = Scaled(3.0f);
    const ImVec2 GroupOrigin = ImGui::GetCursorScreenPos();
    const float fTextX = GroupOrigin.x + fPadX;

    // Pass 1: hit buttons & input updates so focus is current before animating.
    ImVec2 aTextSizes[8];
    int32 lTriggered = -1;
    for (int32 i = 0; i != lItemCount; i++) {
        const int32 lIdx = s_Page.lCount++;
        if (lIdx < PAGE_MAX_ROWS)
            s_Page.abEnabled[lIdx] = aItems[i].bEnabled;
        aTextSizes[i] = TextSize(HeavyFont(), fFontSize, aItems[i].szLabel);
        const float fHitW = SDL_max(aTextSizes[i].x + fPadX * 2.0f, Scaled(360.0f));
        ImGui::PushID(lIdx);
        ImGui::InvisibleButton("##mainrow", ImVec2(fHitW, fStride));
        const bool bHovered = ImGui::IsItemHovered();
        const bool bClicked = aItems[i].bEnabled && ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImGui::PopID();
        if (aItems[i].bEnabled && bHovered && (s_Input.bMouseMoved || bClicked))
            s_Page.lFocus = lIdx;
        if (bClicked)
            lTriggered = i;
    }

    // Apply Up/Down keyboard & pad navigation immediately so the animated bar
    // starts gliding on the very frame the key is pressed.
    EndPage(LAUNCHER_SCREEN_MAIN);

    const int32 lFocus = SDL_clamp(s_Page.lFocus, 0, lItemCount - 1);
    if (lTriggered < 0 && s_Input.bAccept && aItems[lFocus].bEnabled)
        lTriggered = lFocus;

    s_Page.pszHelp = aItems[lFocus].pszHelp;
    SDL_strlcpy(s_Page.szFocusLabel, aItems[lFocus].szLabel, sizeof(s_Page.szFocusLabel));

    // Target crimson highlight rectangle wrapping the focused item's text.
    const float fTargetH = aTextSizes[lFocus].y + fPadY * 2.0f;
    const float fTargetY = GroupOrigin.y + static_cast<float>(lFocus) * fStride + (fStride - fTargetH) * 0.5f;
    const float fTargetW = aTextSizes[lFocus].x + fPadX * 2.0f;
    SetFocusTarget(ImVec2(GroupOrigin.x, fTargetY), ImVec2(GroupOrigin.x + fTargetW, fTargetY + fTargetH));

    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    // Pass 2: draw all menu labels on top, smoothly blending black -> white as
    // the crimson block glides behind each item.
    for (int32 i = 0; i != lItemCount; i++) {
        const float fRowY = GroupOrigin.y + static_cast<float>(i) * fStride;
        const float fTextY = fRowY + (fStride - aTextSizes[i].y) * 0.5f;
        const ImVec2 TextMin(fTextX, fTextY);
        const ImVec2 TextMax(fTextX + aTextSizes[i].x, fTextY + aTextSizes[i].y);
        const float fCover = FocusItemCoverage(TextMin, TextMax, i == lFocus);
        const ImU32 lBaseColor = aItems[i].bEnabled ? COLOR_TEXT : COLOR_DISABLED;
        const ImU32 lColor = LerpColor(lBaseColor, COLOR_ON_RED, fCover);
        StyledTextAt(pDraw, fFontSize, TextMin, lColor, aItems[i].szLabel, WEIGHT_HEAVY);
    }

    if (lTriggered >= 0) {
        switch (aItems[lTriggered].lAction) {
        case MAIN_ACT_PLAY:
            if (bReady)
                StartGame(false);
            else
                SelectGameFile(DIALOG_PC_DATA);
            break;
        case MAIN_ACT_MISSIONS:
            ModContractsClearActive();
            ResetFocus(LAUNCHER_SCREEN_QUICK_START);
            s_Launcher.eScreen = LAUNCHER_SCREEN_QUICK_START;
            break;
        case MAIN_ACT_LUA:
            ReadLauncherPage(lModes == 1 ? pFirst : 0, 0);
            break;
        case MAIN_ACT_RANDOMISER:
            ModContractsClearActive();
            ResetFocus(LAUNCHER_SCREEN_RANDOMISER);
            // On Start, under the difficulty, the seed and Customise.
            nav.alFocus[LAUNCHER_SCREEN_RANDOMISER] = 3;
            nav.bRandomiserCustomise = false;
            s_Launcher.eScreen = LAUNCHER_SCREEN_RANDOMISER;
            break;
        case MAIN_ACT_CONTRACTS:
            ModContractsRefresh();
            ResetFocus(LAUNCHER_SCREEN_CONTRACTS);
            s_Launcher.eScreen = LAUNCHER_SCREEN_CONTRACTS;
            break;
        case MAIN_ACT_MODS:
            nav.lSelectedMod = -1;
            nav.szModPageId[0] = 0;
            ModManagerRefresh();
            ResetFocus(LAUNCHER_SCREEN_MODS);
            s_Launcher.eScreen = LAUNCHER_SCREEN_MODS;
            break;
        case MAIN_ACT_SETTINGS:
            nav.bSettingsInOptions = false;
            s_Launcher.eScreen = LAUNCHER_SCREEN_SETTINGS;
            break;
        case MAIN_ACT_QUIT:
            s_Launcher.bRunning = false;
            break;
        }
    }
}

} // namespace LauncherUI
