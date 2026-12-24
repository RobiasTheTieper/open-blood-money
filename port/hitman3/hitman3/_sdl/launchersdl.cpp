#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "engine/system/_sdl/safeareasdl.h"
#include "hitman3/hitman3/_sdl/launcherartsdl.h"
#include "hitman3/hitman3/_sdl/launchermodelsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/debug/_sdl/debugserversdl.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/system/_sdl/webfilesdl.h"
#include "engine/system/_sdl/clisdl.h"
#include "engine/system/_sdl/crashcontext.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/system/_sdl/sysinterfacesdl.h"
#include "engine/drawing/old/_sdl/viewportsdl.h"
#include "engine/zwindows/xmlinterface/system/_sdl/defaultoptionssdl.h"
#include "mobile/filepicker.h"
#include "openblood/crt.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "launcher_assets.h"
#ifndef OPENBLOOD_VERSION
#define OPENBLOOD_VERSION "v0.1.0"
#endif
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlgpu3.h"

using namespace LauncherUI;

namespace LauncherUI {

static const float FONT_SIZE = 18.0f;
static const float CONDENSED_SIZE = 24.0f;
static const int32 CAPTURE_FRAMES = 4;

} // namespace LauncherUI

const unsigned char *LauncherFontData(int *plSize)
{
    *plSize = static_cast<int>(sizeof(BarlowMedium) - 1);
    return BarlowMedium;
}

const unsigned char *LauncherCondensedFontData(int *plSize)
{
    *plSize = static_cast<int>(sizeof(BarlowCondensedSemiBold) - 1);
    return BarlowCondensedSemiBold;
}

const unsigned char *LauncherHeavyFontData(int *plSize)
{
    *plSize = static_cast<int>(sizeof(BarlowCondensedBold) - 1);
    return BarlowCondensedBold;
}

namespace LauncherUI {

static const SLauncherPaletteSDL s_LightPalette = {
    IM_COL32(243, 242, 238, 255),
    IM_COL32(11, 11, 12, 255),
    IM_COL32(46, 45, 44, 255),
    IM_COL32(115, 114, 112, 255),
    IM_COL32(174, 172, 165, 255),
    IM_COL32(215, 213, 206, 255),
    IM_COL32(207, 203, 195, 255),
    IM_COL32(96, 94, 90, 255),
    IM_COL32(60, 58, 56, 255),
    IM_COL32(226, 223, 215, 255),
    IM_COL32(22, 130, 62, 255),
    IM_COL32(255, 255, 255, 255),
    ImVec4(0.91f, 0.90f, 0.88f, 1.0f),
    ImVec4(1.0f, 1.0f, 1.0f, 0.85f),
    ImVec4(0.88f, 0.87f, 0.84f, 1.0f),
    ImVec4(0.84f, 0.83f, 0.80f, 1.0f),
};

static const SLauncherPaletteSDL s_DarkPalette = {
    IM_COL32(21, 21, 23, 255),
    IM_COL32(238, 236, 231, 255),
    IM_COL32(206, 204, 199, 255),
    IM_COL32(148, 146, 141, 255),
    IM_COL32(88, 87, 84, 255),
    IM_COL32(50, 49, 48, 255),
    IM_COL32(60, 59, 57, 255),
    IM_COL32(172, 170, 165, 255),
    IM_COL32(205, 203, 198, 255),
    IM_COL32(36, 36, 38, 255),
    IM_COL32(84, 196, 118, 255),
    IM_COL32(21, 21, 23, 255),
    ImVec4(0.15f, 0.15f, 0.16f, 1.0f),
    ImVec4(0.18f, 0.18f, 0.19f, 0.85f),
    ImVec4(0.23f, 0.23f, 0.24f, 1.0f),
    ImVec4(0.20f, 0.20f, 0.20f, 1.0f),
};

const SLauncherPaletteSDL *s_pPalette = &s_LightPalette;
static void UpdateTheme(bool bForce);

static const ImVec4 Crimson(0.808f, 0.047f, 0.141f, 1.0f);

static const char *PageTitle(ELauncherScreen screen)
{
    switch (screen) {
    case LAUNCHER_SCREEN_QUICK_START:
        return "QUICK PLAY";
    case LAUNCHER_SCREEN_CONTRACTS:
        return "CONTRACTS";
    case LAUNCHER_SCREEN_MODS:
        return nav.szModPageId[0] ? nav.szModPageTitle : "MODS";
    case LAUNCHER_SCREEN_SETTINGS:
        return "SETTINGS";
    case LAUNCHER_SCREEN_LUA:
        return nav.pPageMod ? Upper(ModJsonString(nav.pLuaPage, "title", nav.pPageMod->szGamemodeTitle)) : "GAME MODES";
    case LAUNCHER_SCREEN_RANDOMISER: {
        const SModInfo *pMode = ModManagerMenuGamemode();
        if (pMode && nav.bRandomiserCustomise) {
            static char s_szTitle[96];
            SDL_snprintf(s_szTitle, sizeof(s_szTitle), "%s  \xC2\xB7  CUSTOMISE", Upper(pMode->szGamemodeTitle));
            return s_szTitle;
        }
        return pMode ? Upper(pMode->szGamemodeTitle) : "";
    }
    default:
        return "";
    }
}

// The footer's key caps: a label in a rounded box, or drawn arrows.
static float KeyCapWidth(const char *pszKey)
{
    const float fKeySize = MenuSize(14.0f, 20.0f);
    const float fPad = Scaled(8.0f);
    const float fCapHeight = MenuSize(28.0f, 34.0f);
    return SDL_max(fCapHeight, TextSize(BoldFont(), fKeySize, pszKey).x + fPad * 2.0f);
}

static float DrawKeyCap(ImDrawList *pDraw, float x, float fCentreY, const char *pszKey, int32 lArrow)
{
    const float fKeySize = MenuSize(14.0f, 20.0f);
    const float fCapHeight = MenuSize(28.0f, 34.0f);
    const float fCapWidth = lArrow ? fCapHeight : KeyCapWidth(pszKey);
    pDraw->AddRect(ImVec2(x, fCentreY - fCapHeight * 0.5f), ImVec2(x + fCapWidth, fCentreY + fCapHeight * 0.5f), COLOR_TEXT, Scaled(4.0f), 0,
        Scaled(1.5f));
    const float fMid = x + fCapWidth * 0.5f;
    const float a = Scaled(4.5f);
    if (lArrow == 1) {
        ChevronLeft(pDraw, fMid, fCentreY, a, COLOR_TEXT, 1.6f);
    } else if (lArrow == 2) {
        ChevronRight(pDraw, fMid, fCentreY, a, COLOR_TEXT, 1.6f);
    } else {
        const ImVec2 KeySize = TextSize(BoldFont(), fKeySize, pszKey);
        StyledTextAt(pDraw, fKeySize, ImVec2(fMid - KeySize.x * 0.5f, fCentreY - KeySize.y * 0.5f), COLOR_TEXT, pszKey, WEIGHT_BOLD);
    }
    return x + fCapWidth;
}

float PromptWidth(const SPrompt &Prompt)
{
    const float fActionSize = MenuSize(15.0f, 22.0f);
    const float fTrack = Scaled(2.0f);
    const float fGap = Scaled(5.0f);
    float fCapW = 0.0f;
    char szKeys[32];
    SDL_strlcpy(szKeys, Prompt.pszKey, sizeof(szKeys));
    char *pszKey = szKeys;
    for (;;) {
        char *pszSplit = SDL_strstr(pszKey, "  ");
        if (pszSplit)
            *pszSplit = 0;
        fCapW += KeyCapWidth(pszKey);
        if (!pszSplit)
            break;
        fCapW += fGap;
        pszKey = pszSplit + 2;
    }
    return fCapW + Scaled(10.0f) + TrackedTextWidth(fActionSize, Prompt.pszAction, fTrack);
}

float DrawPrompt(ImDrawList *pDraw, float x, float fCentreY, const SPrompt &Prompt)
{
    const float fActionSize = MenuSize(15.0f, 22.0f);
    const float fTrack = Scaled(2.0f);
    const float fGap = Scaled(5.0f);
    char szKeys[32];
    SDL_strlcpy(szKeys, Prompt.pszKey, sizeof(szKeys));
    char *pszKey = szKeys;
    for (;;) {
        char *pszSplit = SDL_strstr(pszKey, "  ");
        if (pszSplit)
            *pszSplit = 0;
        x = DrawKeyCap(pDraw, x, fCentreY, pszKey, 0);
        if (!pszSplit)
            break;
        x += fGap;
        pszKey = pszSplit + 2;
    }
    const float fLabelW = TrackedTextWidth(fActionSize, Prompt.pszAction, fTrack);
    TrackedTextAt(pDraw, fActionSize, ImVec2(x + Scaled(10.0f), fCentreY - fActionSize * 0.52f), COLOR_TEXT, Prompt.pszAction, fTrack, WEIGHT_BOLD);
    return x + Scaled(10.0f) + fLabelW;
}

// White Room bottom bar: no dark backdrop, help copy aligned to the table left
// edge, and crisp right-aligned keycap prompts.
static void DrawFooter(const ImVec2 &Origin, const ImVec2 &Area, float fMargin, float fTableLeft)
{
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const bool bPad = s_Launcher.activePad != 0;
    const ELauncherScreen screen = s_Launcher.eScreen;
    const float fCentreY = Origin.y + Area.y - Scaled(52.0f);
    const float fRightEdge = Origin.x + Area.x - fMargin;

    enum EFooterAction {
        FOOTER_NONE = 0,
        FOOTER_RESET,
        FOOTER_BACK,
        FOOTER_START
    };
    struct SFooterPrompt {
        SPrompt Prompt;
        EFooterAction eAction;
    };
    SFooterPrompt aPrompts[5];
    int32 lCount = 0;
    const char *pszSelect = bPad ? PadLabel(SDL_GAMEPAD_BUTTON_SOUTH) : "Enter";
    const char *pszBack = bPad ? PadLabel(SDL_GAMEPAD_BUTTON_EAST) : "Esc";
    const char *pszClear = bPad ? PadLabel(SDL_GAMEPAD_BUTTON_NORTH) : "Del";

    if (s_Launcher.lCaptureSlot != CAPTURE_NONE) {
        aPrompts[lCount++] = { { PROMPT_TEXT, "...", "PRESS THE NEW INPUT" }, FOOTER_NONE };
    } else if (screen == LAUNCHER_SCREEN_MAIN) {
        aPrompts[lCount++] = { { PROMPT_TEXT, pszSelect, "SELECT" }, FOOTER_NONE };
    } else if (screen == LAUNCHER_SCREEN_SETTINGS && !nav.bSettingsInOptions) {
        aPrompts[lCount++] = { { PROMPT_TEXT, pszSelect, "SELECT" }, FOOTER_NONE };
        aPrompts[lCount++] = { { PROMPT_TEXT, pszBack, "BACK" }, FOOTER_BACK };
    } else if (screen == LAUNCHER_SCREEN_QUICK_START && nav.lQuickPanel >= 0) {
        aPrompts[lCount++] = { { PROMPT_TEXT, pszSelect, "SELECT" }, FOOTER_NONE };
        aPrompts[lCount++] = { { PROMPT_TEXT, pszBack, "DONE" }, FOOTER_BACK };
    } else {
        const bool bBindings = screen == LAUNCHER_SCREEN_SETTINGS && nav.lTab == TAB_BUTTONS && s_Page.bFocusClears;
        if (screen == LAUNCHER_SCREEN_SETTINGS && (nav.lTab == TAB_DISPLAY || nav.lTab == TAB_CONTROLS || nav.lTab == TAB_BUTTONS))
            aPrompts[lCount++] = { { PROMPT_TEXT, "R", "DEFAULTS" }, FOOTER_RESET };
        if (bBindings)
            aPrompts[lCount++] = { { PROMPT_TEXT, pszSelect, "REBIND" }, FOOTER_NONE };
        if (s_Page.bFocusClears)
            aPrompts[lCount++] = { { PROMPT_TEXT, pszClear, "CLEAR" }, FOOTER_NONE };
        if (screen == LAUNCHER_SCREEN_QUICK_START) {
            aPrompts[lCount++] = { { PROMPT_TEXT, pszSelect, "SELECT" }, FOOTER_NONE };
            aPrompts[lCount++] = { { PROMPT_TEXT, bPad ? "LB  RB" : "Q  E", "SLOT" }, FOOTER_NONE };
        }
        if ((screen == LAUNCHER_SCREEN_QUICK_START && CanPlay()) ||
            (screen == LAUNCHER_SCREEN_RANDOMISER && !nav.bRandomiserCustomise && RandomiserCanStart()))
            aPrompts[lCount++] = { { PROMPT_TEXT, bPad ? "Start" : "P", "START" }, FOOTER_START };
        if (screen == LAUNCHER_SCREEN_MODS && nav.lSelectedMod >= 0 && !nav.szModPageId[0])
            aPrompts[lCount++] = { { PROMPT_TEXT, bPad ? "LB  RB" : "Q  E", "ORDER" }, FOOTER_NONE };
        aPrompts[lCount++] = { { PROMPT_TEXT, pszBack, "BACK" }, FOOTER_BACK };
    }

    const float fPromptGap = Scaled(28.0f);
    float fPromptsW = 0.0f;
    for (int32 i = 0; i != lCount; i++)
        fPromptsW += PromptWidth(aPrompts[i].Prompt) + (i ? fPromptGap : 0.0f);

    float x = fRightEdge - fPromptsW;
    for (int32 i = 0; i != lCount; i++) {
        const float fW = PromptWidth(aPrompts[i].Prompt);
        if (aPrompts[i].eAction != FOOTER_NONE) {
            ImGui::SetCursorScreenPos(ImVec2(x - Scaled(4.0f), fCentreY - Scaled(18.0f)));
            ImGui::PushID(900 + i);
            ImGui::InvisibleButton("##fp", ImVec2(fW + Scaled(8.0f), Scaled(36.0f)));
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                if (aPrompts[i].eAction == FOOTER_BACK) {
                    StopCapture();
                    if (screen == LAUNCHER_SCREEN_QUICK_START && nav.lQuickPanel >= 0) {
                        nav.lQuickPanel = -1;
                    } else if (screen == LAUNCHER_SCREEN_SETTINGS && nav.bSettingsInOptions) {
                        nav.bSettingsInOptions = false;
                        s_lDraggingSliderRow = -1;
                    } else {
                        Back();
                    }
                } else if (aPrompts[i].eAction == FOOTER_RESET) {
                    if (nav.lTab == TAB_DISPLAY)
                        ResetDisplay();
                    else if (nav.lTab == TAB_CONTROLS)
                        SettingsDefaultControlOptions(&Settings());
                    else if (nav.lTab == TAB_BUTTONS)
                        OpenButtonsDefaultsChoice();
                } else if (aPrompts[i].eAction == FOOTER_START && screen == LAUNCHER_SCREEN_RANDOMISER) {
                    StartRandomiser(true);
                } else if (aPrompts[i].eAction == FOOTER_START && CanPlay()) {
                    StartGame(true);
                }
            }
            ImGui::PopID();
        }
        DrawPrompt(pDraw, x, fCentreY, aPrompts[i].Prompt);
        x += fW + fPromptGap;
    }

    // On phones use the space below the sidebar for wrapped help text.
    if (screen != LAUNCHER_SCREEN_MAIN && s_Page.pszHelp && s_Page.pszHelp[0]) {
        const float fHelpLeft = s_Page.bPhoneMenu ? Origin.x + fMargin : fTableLeft;
        const float fHelpMaxW = SDL_max(Scaled(200.0f), fRightEdge - fPromptsW - Scaled(32.0f) - fHelpLeft);
        const float fHelpSize = MenuSize(16.5f, 24.0f);
        const char *pszHelp = s_Page.bPhoneMenu ? EllipsizeLines(BodyFont(), fHelpSize, s_Page.pszHelp, fHelpMaxW, 4) : s_Page.pszHelp;
        const ImVec2 HelpSize = BodyFont()->CalcTextSizeA(fHelpSize, FLT_MAX, fHelpMaxW, pszHelp);
        pDraw->AddText(BodyFont(), fHelpSize, ImVec2(fHelpLeft, fCentreY - HelpSize.y * 0.5f), COLOR_BODY, pszHelp, 0, fHelpMaxW);
    } else if (screen == LAUNCHER_SCREEN_MAIN && !CanPlay()) {
        const char *pszWarn = Settings().szPcInstallPath[0]
            ? "Could not open the selected game data."
            : "No Blood Money game data found.";
        TextAt(pDraw, BodyFont(), Scaled(16.0f), ImVec2(Origin.x + fMargin, fCentreY - Scaled(8.0f)), COLOR_RED, pszWarn);
    }

    if (screen == LAUNCHER_SCREEN_MAIN) {
        const char *pszVersion = OPENBLOOD_VERSION;
        const float fVerSize = Scaled(11.5f);
        const ImVec2 VerSize = TextSize(BodyFont(), fVerSize, pszVersion);
        TextAt(pDraw, BodyFont(), fVerSize, ImVec2(fRightEdge - VerSize.x, Origin.y + Area.y - VerSize.y - Scaled(10.0f)),
            IM_COL32(107, 114, 128, 175), pszVersion);
    }
}

static SDL_FRect LauncherBounds()
{
    const ImGuiViewport *pViewport = ImGui::GetMainViewport();
    return SafeContentRect({ pViewport->WorkPos.x, pViewport->WorkPos.y, pViewport->WorkSize.x, pViewport->WorkSize.y },
        WindowSafeArea(s_Launcher.pWindow));
}

// User-supplied descriptions can run past the footer at phone text sizes.
// This column has no buttons, so a drag can scroll it independently of the list.
static void DrawPageSidebar(ELauncherScreen screen, ImVec2 Min, float fWidth, float fBottom)
{
    if (s_Page.bPhoneMenu) {
        ImGui::SetCursorScreenPos(Min);
        ImGui::PushID(screen);
        ImGui::BeginChild("Sidebar", ImVec2(fWidth + Scaled(14.0f), fBottom - Min.y), ImGuiChildFlags_None,
            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        const ImGuiIO &io = ImGui::GetIO();
        const ImVec2 start = io.MouseClickedPos[ImGuiMouseButton_Left];
        if (s_Launcher.entering)
            ImGui::SetScrollY(0.0f);
        else if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) && start.x >= Min.x && start.x < Min.x + fWidth && start.y >= Min.y && start.y < fBottom)
            ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
        Min = ImGui::GetCursorScreenPos();
    }
    float fHeight = 0.0f;
    if (screen == LAUNCHER_SCREEN_CONTRACTS)
        fHeight = DrawContractCard(Min, fWidth);
    else if (screen == LAUNCHER_SCREEN_RANDOMISER)
        fHeight = DrawRandomiserCard(Min, fWidth);
    else if (screen == LAUNCHER_SCREEN_LUA)
        fHeight = DrawHelpCard(Min, fWidth, ModJsonString(nav.pLuaPage, "heading", "GAME MODES"),
            ModJsonString(nav.pLuaPage, "description", "Choose a game mode."));
    else if (screen == LAUNCHER_SCREEN_MODS)
        fHeight = DrawModCard(Min, fWidth);
    if (s_Page.bPhoneMenu) {
        ImGui::Dummy(ImVec2(fWidth, fHeight));
        EndScrollList();
        ImGui::PopID();
    }
}

static void DrawFrame()
{
    const ImGuiViewport *pViewport = ImGui::GetMainViewport();
    const SDL_FRect bounds = LauncherBounds();
    const ImVec2 area(bounds.w, bounds.h);
    const ImVec2 origin(bounds.x, bounds.y);
    const ELauncherScreen screen = s_Launcher.eScreen;
    // Phone windows can be in points (iOS) or pixels (Android). Use the
    // display scale to choose a layout, then draw in ImGui window units.
    const int height = static_cast<int>(area.y * ImGui::GetIO().DisplayFramebufferScale.y);
    const bool phone = DISPLAY_FULLSCREEN_ONLY && !STouchViewportSDL::IsTablet(height, SDL_GetWindowDisplayScale(s_Launcher.pWindow));
    const bool phoneQuickPlay = phone && screen == LAUNCHER_SCREEN_QUICK_START;
    // Enlarge secondary text and its controls without rescaling the titles.
    s_Page.bPhoneMenu = phone && screen != LAUNCHER_SCREEN_MAIN;
    // A gamemode can add a third row of loadout cards.
    const float phoneHeight = phoneQuickPlay && HasCardSettings(ModManagerActiveGamemodeMod()) ? 840.0f : 720.0f;
    // A 1440p or 4K window grows with its height as a smaller one does, but
    // no wider than a 16:9 one: a tall window has no room for it.
    const float desktop = SDL_min(area.y / 900.0f, SDL_max(area.x / 1600.0f, 1.5f));
    s_Page.fScale = SDL_clamp(phone ? SDL_min(area.y / phoneHeight, area.x / 1280.0f) : desktop, DISPLAY_FULLSCREEN_ONLY ? 0.25f : 0.40f, 4.0f);
    DrawBackdrop(pViewport->Pos, pViewport->Size);
    const float fMargin = SDL_clamp(area.x * 0.048f, Scaled(28.0f), Scaled(92.0f));
    const float fSidebarW = SDL_clamp(area.x * 0.255f, Scaled(220.0f), Scaled(420.0f));
    const float fTableLeft = origin.x + SDL_max(fMargin + fSidebarW + Scaled(48.0f), area.x * 0.355f);
    const float fTableW = SDL_max(Scaled(320.0f), origin.x + area.x - fMargin - fTableLeft);
    s_Page.fTableLeft = fTableLeft;
    s_Page.fRowWidth = fTableW;

    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(area);
    ImGuiWindowFlags lFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::Begin("##launcher", 0, lFlags);
    s_Launcher.entering = screen != s_Launcher.lastDrawn || ImGui::GetFrameCount() == 1;
    if (s_Launcher.entering) {
        s_Page.touch = {};
        s_Launcher.lastDrawn = screen;
        s_Page.bScrollToFocus = true;
    }
    ReadMenuInput();
    // The visible list publishes its hit area again each frame.
    s_Page.touch.bounds = {};
    if (nav.editingTouchLayout) {
        s_Page.touch.EndFrame();
        if (TouchControlsEditLayout(s_Launcher.pWindow) || s_Input.bBack || s_Input.bAccept) {
            nav.editingTouchLayout = false;
            TouchControlsCoreReset();
            SettingsSave();
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
        return;
    }
    if (nav.bChooseDefaults) {
        s_Page.touch.EndFrame();
        DrawDefaultsChoice(origin, area);
        ImGui::End();
        ImGui::PopStyleVar(2);
        return;
    }
    s_FocusAnim.bHasTarget = false;
    s_FocusAnim.bSteppedThisFrame = false;
    s_FocusAnim.bHasClip = false;

    if (screen == LAUNCHER_SCREEN_SETTINGS && s_Input.bBack && nav.bSettingsInOptions) {
        nav.bSettingsInOptions = false;
        s_lDraggingSliderRow = -1;
        s_Input.bBack = false;
    }

    // Quick Play already has its own Back, Done and Start buttons. Omit
    // the duplicate footer and its hit boxes on the phone layout.
    const float fListBottom = origin.y + area.y - Scaled(phoneQuickPlay ? 28.0f : 104.0f);
    if (screen == LAUNCHER_SCREEN_MAIN) {
        LauncherModelEnsureLoaded(CanPlay() ? LauncherGameSource() : 0, s_Launcher.pszCapturePath != 0);
        DrawMainEyebrow(origin, area, fMargin);
        ImGui::SetCursorScreenPos(ImVec2(origin.x + fMargin - Scaled(22.0f), origin.y + SDL_max(area.y * 0.165f, Scaled(108.0f))));
        ImGui::BeginGroup();
        DrawMainScreen();
        ImGui::EndGroup();
    } else {
        if (screen != LAUNCHER_SCREEN_QUICK_START)
            DrawSubpageHeader(origin, fMargin, PageTitle(screen));
        const float fSidebarTop = origin.y + Scaled(148.0f);
        const float fTableTop = origin.y + Scaled(112.0f);
        if (screen == LAUNCHER_SCREEN_QUICK_START) {
            DrawQuickPlay(origin, area, fMargin, fListBottom);
        } else if (screen == LAUNCHER_SCREEN_SETTINGS) {
            if (s_Launcher.entering && !DISPLAY_FULLSCREEN_ONLY)
                LoadDisplayModes();
            UpdateSettingsSidebarInput();
            ImGui::SetCursorScreenPos(ImVec2(fTableLeft, fTableTop));
            ImGui::BeginGroup();
            DrawSettingsTab(fListBottom);
            ImGui::EndGroup();
            DrawSettingsSidebar(ImVec2(origin.x + fMargin, fSidebarTop), fSidebarW);
        } else {
            ImGui::SetCursorScreenPos(ImVec2(fTableLeft, fTableTop));
            ImGui::BeginGroup();
            if (screen == LAUNCHER_SCREEN_CONTRACTS)
                DrawContractsPage(fListBottom);
            else if (screen == LAUNCHER_SCREEN_MODS)
                DrawModsPage(fListBottom);
            else if (screen == LAUNCHER_SCREEN_RANDOMISER)
                DrawRandomiserPage(fListBottom);
            else if (screen == LAUNCHER_SCREEN_LUA)
                DrawLuaPage(fListBottom);
            ImGui::EndGroup();
            DrawPageSidebar(screen, ImVec2(origin.x + fMargin, fSidebarTop), fSidebarW, fListBottom);
        }
    }

    s_Page.touch.EndFrame();
    if (s_FocusAnim.bHasTarget) {
        ImDrawList *pBg = ImGui::GetBackgroundDrawList();
        pBg->PushClipRect(origin, ImVec2(origin.x + area.x, origin.y + area.y), true);
        const bool bApplyClip = s_FocusAnim.bHasClip && s_FocusAnim.fX >= s_FocusAnim.ClipMin.x - Scaled(4.0f);
        if (bApplyClip)
            pBg->PushClipRect(s_FocusAnim.ClipMin, s_FocusAnim.ClipMax, true);
        pBg->AddRectFilled(ImVec2(s_FocusAnim.fX, s_FocusAnim.fY),
            ImVec2(s_FocusAnim.fX + s_FocusAnim.fW, s_FocusAnim.fY + s_FocusAnim.fH), COLOR_RED);
        if (bApplyClip)
            pBg->PopClipRect();
        pBg->PopClipRect();
    }

    if (!phoneQuickPlay)
        DrawFooter(origin, area, fMargin, screen == LAUNCHER_SCREEN_QUICK_START ? origin.x + fMargin : fTableLeft);
    if (screen != LAUNCHER_SCREEN_MAIN && s_Input.bBack) {
        StopCapture();
        Back();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void DrawInto(SDL_GPUCommandBuffer *pCommands, ImDrawData *pDrawData, SDL_GPUTexture *pTexture, uint32 lWidth, uint32 lHeight);
// Draws the frame into a texture of the window's size and writes it as a PNG.
static void CaptureFrame(SDL_GPUCommandBuffer *pCommands, ImDrawData *pDrawData, uint32 lWidth, uint32 lHeight);

// The built-in FPS counter mod's counter (port/builtin_mods/fps_counter), drawn
// here as in play, since the launcher runs no mods: the frames of the last
// half second in the top left corner, green within 5% of the rate the frames
// are paced at, yellow within 20%, red below that. The launcher presents with
// vertical sync, so that rate is the display's refresh rate.
static void DrawFpsCounter()
{
    static Uint64 s_lStartNs;
    static uint32 s_lFrames;
    static float s_fRate;
    const SModSettingDef *pShow = ModManagerFindSetting("openblood.fps_counter", "show");
    if (!pShow || !pShow->bValueBool) {
        s_lStartNs = 0;
        s_fRate = 0.0f;
        return;
    }
    const Uint64 lNowNs = SDL_GetTicksNS();
    if (!s_lStartNs) {
        s_lStartNs = lNowNs;
        s_lFrames = 0;
        return;
    }
    s_lFrames++;
    const Uint64 lElapsedNs = lNowNs - s_lStartNs;
    if (lElapsedNs >= SDL_NS_PER_SECOND / 2) {
        s_fRate = static_cast<float>(static_cast<double>(s_lFrames) * 1e9 / static_cast<double>(lElapsedNs));
        s_lFrames = 0;
        s_lStartNs = lNowNs;
    }
    if (s_fRate <= 0.0f)
        return;
    const SDL_DisplayMode *pMode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(s_Launcher.pWindow));
    const float fLimit = pMode && pMode->refresh_rate > 0.0f ? pMode->refresh_rate : s_fRate;
    const float fShare = s_fRate / fLimit;
    const ImU32 lColor = fShare >= 0.95f ? IM_COL32(0x5a, 0xd2, 0x5a, 0xff)
        : fShare >= 0.80f                ? IM_COL32(0xf0, 0xc8, 0x38, 0xff)
                                         : IM_COL32(0xe8, 0x34, 0x3c, 0xff);
    char szText[32];
    SDL_snprintf(szText, sizeof(szText), "%d FPS", static_cast<int>(s_fRate + 0.5f));
    const SDL_FRect bounds = LauncherBounds();
    float fSize = bounds.h * 0.02f;
#if defined(SDL_PLATFORM_IOS)
    // Match the built-in mod's minimum in iOS points, including on the main menu.
    fSize = SDL_max(fSize, 17.0f);
#endif
    const ImVec2 Text = TextSize(BoldFont(), fSize, szText);
    const float fPad = fSize * 0.3f;
    const ImVec2 Corner(bounds.x + bounds.h * 0.01f, bounds.y + bounds.h * 0.01f);
    ImDrawList *pDraw = ImGui::GetForegroundDrawList();
    pDraw->AddRectFilled(Corner, ImVec2(Corner.x + Text.x + fPad * 2.0f, Corner.y + Text.y + fPad), IM_COL32(6, 6, 7, 140));
    TextAt(pDraw, BoldFont(), fSize, ImVec2(Corner.x + fPad, Corner.y + fPad * 0.5f), lColor, szText);
}

static void BeginLauncherFrame()
{
    ImGui_ImplSDLGPU3_NewFrame();
    BeginMenuInputFrame();
    UpdateMenuGamepad();
    UpdateTheme(false);
    ImGui::NewFrame();

    // ImGui applies the current display density when a font becomes active.
    // Our draw lists measure and draw these weights directly, so activate
    // each before layout without changing the menu's logical font sizes.
    ImGui::PushFont(BoldFont(), 0.0f);
    ImGui::PopFont();
    ImGui::PushFont(HeavyFont(), 0.0f);
    ImGui::PopFont();
}

static void RenderFrame()
{
    BeginLauncherFrame();
    DrawFrame();
    DrawFpsCounter();
    ImGui::Render();
    SDL_GPUCommandBuffer *pCommands = SDL_AcquireGPUCommandBuffer(s_Launcher.pDevice);
    if (!pCommands)
        return;
    ImDrawData *pDrawData = ImGui::GetDrawData();
    if (s_Launcher.pszCapturePath && ++s_Launcher.lCaptureFrames >= CAPTURE_FRAMES) {
        int iWidth = 0;
        int iHeight = 0;
        SDL_GetWindowSizeInPixels(s_Launcher.pWindow, &iWidth, &iHeight);
        CaptureFrame(pCommands, pDrawData, static_cast<uint32>(iWidth), static_cast<uint32>(iHeight));
        s_Launcher.bRunning = false;
        return;
    }
    SDL_GPUTexture *pSwapchain = 0;
    uint32 lSwapW = 0;
    uint32 lSwapH = 0;
    const Uint64 lWaitStart = SDL_GetTicksNS();
    const bool bAcquired = SDL_WaitAndAcquireGPUSwapchainTexture(pCommands, s_Launcher.pWindow, &pSwapchain, &lSwapW, &lSwapH);
    s_Launcher.lPerfWaitNs += SDL_GetTicksNS() - lWaitStart;
    if (!bAcquired || !pSwapchain) {
        SDL_SubmitGPUCommandBuffer(pCommands);
        return;
    }
    DrawInto(pCommands, pDrawData, pSwapchain, lSwapW, lSwapH);
    SDL_SubmitGPUCommandBuffer(pCommands);
}

static void DrawInto(SDL_GPUCommandBuffer *pCommands, ImDrawData *pDrawData, SDL_GPUTexture *pTexture, uint32 lWidth, uint32 lHeight)
{
    // The weapons' pictures the frame asked for, before it draws them.
    LauncherModelDrawPictures(pCommands, s_Launcher.pszCapturePath ? 0.0f : SDL_clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f));
    ImGui_ImplSDLGPU3_PrepareDrawData(pDrawData, pCommands);
    const bool bDrawModel = s_Launcher.eScreen == LAUNCHER_SCREEN_MAIN && LauncherModelReady();
    if (bDrawModel) {
        const float fDt = s_Launcher.pszCapturePath ? 0.0f : SDL_clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
        LauncherModelDraw(pCommands, pTexture, lWidth, lHeight, fDt);
    }
    SDL_GPUColorTargetInfo Target;
    SDL_zero(Target);
    Target.texture = pTexture;
    Target.load_op = bDrawModel ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    Target.store_op = SDL_GPU_STOREOP_STORE;
    const ImVec4 Paper = ImGui::ColorConvertU32ToFloat4(COLOR_BG);
    Target.clear_color.r = Paper.x;
    Target.clear_color.g = Paper.y;
    Target.clear_color.b = Paper.z;
    Target.clear_color.a = 1.0f;
    SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCommands, &Target, 1, 0);
    if (pPass) {
        ImGui_ImplSDLGPU3_RenderDrawData(pDrawData, pCommands, pPass);
        SDL_EndGPURenderPass(pPass);
    }
}

static void CaptureFrame(SDL_GPUCommandBuffer *pCommands, ImDrawData *pDrawData, uint32 lWidth, uint32 lHeight)
{
    if (s_Launcher.bCaptureModel) {
        if (!LauncherModelReady()) {
            SDL_Log("launcher capture: select a game source with the Silverballers model");
            SDL_CancelGPUCommandBuffer(pCommands);
            return;
        }
        lWidth = lHeight = 1024;
    }
    const SDL_GPUTextureFormat Format = SDL_GetGPUSwapchainTextureFormat(s_Launcher.pDevice, s_Launcher.pWindow);
    SDL_GPUTextureCreateInfo TextureInfo;
    SDL_zero(TextureInfo);
    TextureInfo.type = SDL_GPU_TEXTURETYPE_2D;
    TextureInfo.format = Format;
    TextureInfo.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    TextureInfo.width = lWidth;
    TextureInfo.height = lHeight;
    TextureInfo.layer_count_or_depth = 1;
    TextureInfo.num_levels = 1;
    SDL_GPUTexture *pTexture = SDL_CreateGPUTexture(s_Launcher.pDevice, &TextureInfo);
    SDL_GPUTransferBufferCreateInfo BufferInfo;
    SDL_zero(BufferInfo);
    BufferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    BufferInfo.size = lWidth * lHeight * 4;
    SDL_GPUTransferBuffer *pReadback = SDL_CreateGPUTransferBuffer(s_Launcher.pDevice, &BufferInfo);
    if (!pTexture || !pReadback) {
        SDL_Log("launcher capture: %s", SDL_GetError());
        SDL_SubmitGPUCommandBuffer(pCommands);
        if (pReadback)
            SDL_ReleaseGPUTransferBuffer(s_Launcher.pDevice, pReadback);
        if (pTexture)
            SDL_ReleaseGPUTexture(s_Launcher.pDevice, pTexture);
        return;
    }
    if (s_Launcher.bCaptureModel)
        LauncherModelDraw(pCommands, pTexture, lWidth, lHeight, 0.0f, true);
    else
        DrawInto(pCommands, pDrawData, pTexture, lWidth, lHeight);
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCommands);
    SDL_GPUTextureRegion Region;
    SDL_zero(Region);
    Region.texture = pTexture;
    Region.w = lWidth;
    Region.h = lHeight;
    Region.d = 1;
    SDL_GPUTextureTransferInfo Destination;
    SDL_zero(Destination);
    Destination.transfer_buffer = pReadback;
    SDL_DownloadFromGPUTexture(pCopy, &Region, &Destination);
    SDL_EndGPUCopyPass(pCopy);
    SDL_GPUFence *pFence = SDL_SubmitGPUCommandBufferAndAcquireFence(pCommands);
    SDL_WaitForGPUFences(s_Launcher.pDevice, true, &pFence, 1);
    SDL_ReleaseGPUFence(s_Launcher.pDevice, pFence);
    uint8 *pPixels = static_cast<uint8 *>(SDL_MapGPUTransferBuffer(s_Launcher.pDevice, pReadback, false));
    if (!pPixels) {
        SDL_Log("launcher capture: %s", SDL_GetError());
        SDL_ReleaseGPUTransferBuffer(s_Launcher.pDevice, pReadback);
        SDL_ReleaseGPUTexture(s_Launcher.pDevice, pTexture);
        return;
    }
    if (Format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || Format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB) {
        for (uint32 i = 0; i != lWidth * lHeight; i++) {
            uint8 lBlue = pPixels[i * 4];
            pPixels[i * 4] = pPixels[i * 4 + 2];
            pPixels[i * 4 + 2] = lBlue;
        }
    }
    if (!GpuWritePNG(s_Launcher.pszCapturePath, pPixels, lWidth, lHeight, s_Launcher.bCaptureModel))
        SDL_Log("launcher capture: cannot write %s", s_Launcher.pszCapturePath);
    SDL_UnmapGPUTransferBuffer(s_Launcher.pDevice, pReadback);
    SDL_ReleaseGPUTransferBuffer(s_Launcher.pDevice, pReadback);
    SDL_ReleaseGPUTexture(s_Launcher.pDevice, pTexture);
}

// ImGui's own widget colours from the palette.
static void SetStyleColors(bool bDark)
{
    ImGuiStyle &style = ImGui::GetStyle();
    if (bDark)
        ImGui::StyleColorsDark(&style);
    else
        ImGui::StyleColorsLight(&style);
    const SLauncherPaletteSDL &P = *s_pPalette;
    const ImVec4 Ink = ImGui::ColorConvertU32ToFloat4(P.lText);
    const ImVec4 Paper = ImGui::ColorConvertU32ToFloat4(P.lBg);
    ImVec4 *c = style.Colors;
    c[ImGuiCol_Text] = Ink;
    c[ImGuiCol_TextDisabled] = ImGui::ColorConvertU32ToFloat4(P.lMuted);
    c[ImGuiCol_WindowBg] = Paper;
    c[ImGuiCol_ChildBg] = Paper;
    c[ImGuiCol_PopupBg] = Paper;
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = P.Surface;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.04f, 0.04f, 0.04f, bDark ? 0.55f : 0.35f);
    c[ImGuiCol_Separator] = c[ImGuiCol_Border] = P.Border;
    c[ImGuiCol_Button] = P.Surface;
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Tab] = P.Field;
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_ButtonHovered] = c[ImGuiCol_TabHovered] = P.FieldHover;
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = Crimson;
    c[ImGuiCol_Header] = c[ImGuiCol_TabSelected] = Crimson;
    c[ImGuiCol_HeaderHovered] = ImVec4(0.86f, 0.14f, 0.22f, 1.0f);
    c[ImGuiCol_SliderGrab] = c[ImGuiCol_CheckMark] = c[ImGuiCol_TabSelectedOverline] = Ink;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(Ink.x, Ink.y, Ink.z, 0.35f);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(Ink.x, Ink.y, Ink.z, 0.03f);
    c[ImGuiCol_NavCursor] = Ink;
    c[ImGuiCol_SliderGrabActive] = Crimson;
    c[ImGuiCol_TableHeaderBg] = P.Surface;
}

// launcher.theme: Automatic follows the system's appearance, read each frame
// so a change there or on the Display tab shows at once.
static bool ThemeIsDark()
{
    const int32 lTheme = Settings().lLauncherTheme;
    if (lTheme == LAUNCHER_THEME_AUTO)
        return SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK;
    return lTheme == LAUNCHER_THEME_DARK;
}

static void UpdateTheme(bool bForce)
{
    const bool bDark = ThemeIsDark();
    const SLauncherPaletteSDL *pPalette = bDark ? &s_DarkPalette : &s_LightPalette;
    if (pPalette == s_pPalette && !bForce)
        return;
    s_pPalette = pPalette;
    SetStyleColors(bDark);
    const ImVec4 Paper = ImGui::ColorConvertU32ToFloat4(pPalette->lBg);
    LauncherModelSetBackground(Paper.x, Paper.y, Paper.z);
}

static void SetStyle()
{
    ImGuiStyle &style = ImGui::GetStyle();
    style.FontSizeBase = FONT_SIZE;
    style.WindowBorderSize = 0;
    style.FrameRounding = 0;
    style.GrabRounding = 0;
    style.TabRounding = 0;
    style.ChildRounding = 0;
    style.ScrollbarRounding = 0;
    style.FramePadding = ImVec2(12, 6);
    style.ItemSpacing = ImVec2(8, 7);
    style.CellPadding = ImVec2(8, 3);
    style.WindowPadding = ImVec2(17, 15);
    style.ScrollbarSize = 11;
    UpdateTheme(true);
}

// An ImGui context with the launcher's fonts and style, drawing to pWindow
// with pDevice; it is left the current one.
static ImGuiContext *CreateImGui(SDL_GPUDevice *pDevice, SDL_Window *pWindow, SDL_GPUTextureFormat Format)
{
    IMGUI_CHECKVERSION();
    // CreateContext keeps the current context when there is one (the debug
    // overlay's, over the game).
    ImGuiContext *pContext = ImGui::CreateContext();
    ImGui::SetCurrentContext(pContext);
    ImGuiIO &Io = ImGui::GetIO();
    Io.IniFilename = 0;
    Io.LogFilename = 0;
    Io.ConfigNavEscapeClearFocusItem = false;
    // The menus read the keys and the pad themselves (ReadMenuInput).
    ImFontConfig font;
    font.FontDataOwnedByAtlas = false;
    Io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(InterMedium), sizeof(InterMedium) - 1, FONT_SIZE, &font);
    s_Launcher.pBoldFont = Io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(InterBold), sizeof(InterBold) - 1, FONT_SIZE, &font);
    s_Launcher.pHeavyFont = Io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(InterDisplayBlack), sizeof(InterDisplayBlack) - 1, CONDENSED_SIZE, &font);
    SetStyle();
    ImGui_ImplSDL3_InitForSDLGPU(pWindow);
    ImGui_ImplSDLGPU3_InitInfo Info;
    Info.Device = pDevice;
    Info.ColorTargetFormat = Format;
    Info.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    Info.SwapchainComposition = SDL_GPU_SWAPCHAINCOMPOSITION_SDR;
    Info.PresentMode = SDL_GPU_PRESENTMODE_VSYNC;
    ImGui_ImplSDLGPU3_Init(&Info);
    ImGui_ImplSDLGPU3_CreateDeviceObjects();
    return pContext;
}

static bool Open()
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        SDL_Log("launcher: SDL video: %s", SDL_GetError());
        return false;
    }
    s_Launcher.pDevice = GpuCreateDevice();
    if (!s_Launcher.pDevice) {
        GpuReportUnavailable("launcher: SDL_CreateGPUDevice");
        return false;
    }
    CrashContextNoteGpu(s_Launcher.pDevice);
    s_Launcher.pWindow = GpuCreateWindow();
    if (!s_Launcher.pWindow || !SDL_ClaimWindowForGPUDevice(s_Launcher.pDevice, s_Launcher.pWindow)) {
        SDL_Log("launcher: window: %s", SDL_GetError());
        return false;
    }
    s_Launcher.bCanDisableVSync = GpuCanDisableVSync(s_Launcher.pDevice, s_Launcher.pWindow);
    const SDL_GPUTextureFormat Format = SDL_GetGPUSwapchainTextureFormat(s_Launcher.pDevice, s_Launcher.pWindow);
    CreateImGui(s_Launcher.pDevice, s_Launcher.pWindow, Format);
    LauncherModelInit(s_Launcher.pDevice, Format);
    LauncherArtInit(s_Launcher.pDevice);
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, 0, 0);
    RefreshGamepads();
    return true;
}

static void Close(bool bKeepWindow)
{
    if (ImGui::GetCurrentContext()) {
        SDL_WaitForGPUIdle(s_Launcher.pDevice);
        LauncherModelShutdown();
        LauncherArtShutdown();
        ImGui_ImplSDLGPU3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    } else {
        LauncherModelShutdown();
        LauncherArtShutdown();
    }
    CloseGamepads();
    if (bKeepWindow) {
        GpuAdoptWindow(s_Launcher.pDevice, s_Launcher.pWindow);
        return;
    }
    if (s_Launcher.pWindow) {
        if (s_Launcher.pDevice)
            SDL_ReleaseWindowFromGPUDevice(s_Launcher.pDevice, s_Launcher.pWindow);
        SDL_DestroyWindow(s_Launcher.pWindow);
    }
    if (s_Launcher.pDevice)
        SDL_DestroyGPUDevice(s_Launcher.pDevice);
}

} // namespace LauncherUI

bool LauncherRun()
{
    SDL_zero(s_Launcher);
    s_Page.touch = {};
    s_FocusAnim = SFocusHighlightAnim();
    nav.bSettingsInOptions = false;
    StopCapture();
    s_Launcher.bRunning = true;
    s_Launcher.eScreen = LAUNCHER_SCREEN_MAIN;
    nav.bRandomiserCustomise = false;
    // Back from a game started on a main-menu gamemode's page: that page.
    const SModInfo *pMenuMode = ModManagerMenuGamemode();
    if (pMenuMode && SDL_strcasecmp(ModManagerLaunchGamemode(), pMenuMode->szGamemodeId) == 0)
        s_Launcher.eScreen = LAUNCHER_SCREEN_RANDOMISER;
    // Back from Quick Play or a contract: the screen it was started from.
    else if (LauncherQuickPlaySession() &&
        (s_eQuickPlayScreen == LAUNCHER_SCREEN_QUICK_START || s_eQuickPlayScreen == LAUNCHER_SCREEN_CONTRACTS))
        s_Launcher.eScreen = s_eQuickPlayScreen;
    s_Launcher.pszCapturePath = SDL_getenv("OPENBLOOD_LAUNCHER_CAPTURE");
    s_Launcher.bCaptureModel = SDL_getenv("OPENBLOOD_LAUNCHER_MODEL_ONLY") != 0;
    if (!Open()) {
        Close(false);
        return false;
    }
    {
        // The mission page opens as it was left: the mission, the difficulty
        // and the loadout in the chosen slot.
        const SSettingsSDL &S = Settings();
        // The last choice may be a mod level, listed after the 13 missions.
        s_iMission = SDL_clamp(S.lLastMission, LEVEL_M01, static_cast<int>(IM_ARRAYSIZE(s_MissionNames)) + ModManagerLevelCount() - 1);
        s_iDifficulty = SDL_clamp(S.lLastDifficulty, 0, static_cast<int>(IM_ARRAYSIZE(s_Difficulties)) - 1);
        s_iNotoriety = SDL_clamp(S.lLastNotoriety, 0, 100) / 10 * 10;
        LoadoutFromText(S.aszLoadouts[S.lLoadoutSlot]);
    }
    const SCliOptions &Cli = CliOptions();
    char szScreenBuf[64] = "";
    char szTabBuf[32] = "";
    if (Cli.szLauncherScreen[0]) {
        SDL_strlcpy(szScreenBuf, Cli.szLauncherScreen, sizeof(szScreenBuf));
        if (char *pColon = SDL_strchr(szScreenBuf, ':')) {
            *pColon = 0;
            SDL_strlcpy(szTabBuf, pColon + 1, sizeof(szTabBuf));
        }
    }
    if (Cli.szLauncherTab[0])
        SDL_strlcpy(szTabBuf, Cli.szLauncherTab, sizeof(szTabBuf));
    const char *pszScreen = szScreenBuf[0] ? szScreenBuf : SDL_getenv("OPENBLOOD_LAUNCHER_SCREEN");
    const char *pszTab = szTabBuf[0] ? szTabBuf : SDL_getenv("OPENBLOOD_LAUNCHER_TAB");
    if (pszScreen && SDL_strcasecmp(pszScreen, "settings") == 0) {
        s_Launcher.eScreen = LAUNCHER_SCREEN_SETTINGS;
        for (int32 i = 0; pszTab && i != TAB_COUNT; i++) {
            if (SDL_strcasecmp(pszTab, s_apszTabs[i]) == 0)
                nav.lTab = i;
        }
        if (pszTab && SDL_strcasecmp(pszTab, "enhancements") == 0)
            nav.lTab = TAB_GRAPHICS;
    } else if (pszTab && pszTab[0]) {
        s_Launcher.eScreen = LAUNCHER_SCREEN_SETTINGS;
        for (int32 i = 0; i != TAB_COUNT; i++) {
            if (SDL_strcasecmp(pszTab, s_apszTabs[i]) == 0)
                nav.lTab = i;
        }
    }
    if (pszScreen && (SDL_strcasecmp(pszScreen, "quick_start") == 0 || SDL_strcasecmp(pszScreen, "missions") == 0 || SDL_strcasecmp(pszScreen, "setup") == 0)) {
        s_Launcher.eScreen = LAUNCHER_SCREEN_QUICK_START;
        // quick_start:pistol, :smg, :large, :equipment or :notoriety opens that
        // picker.
        static const char *const s_apszPickers[] = { "pistol", "smg", "large", "equipment" };
        for (int32 i = 0; pszTab && i != static_cast<int32>(IM_ARRAYSIZE(s_apszPickers)); i++) {
            if (SDL_strcasecmp(pszTab, s_apszPickers[i]) == 0)
                nav.lQuickPanelOnEnter = QUICK_PISTOL + i;
        }
        if (pszTab && SDL_strcasecmp(pszTab, "notoriety") == 0)
            nav.lQuickPanelOnEnter = QUICK_NOTORIETY;
    }
    if (pszScreen && SDL_strcasecmp(pszScreen, "contracts") == 0) {
        ModContractsRefresh();
        s_Launcher.eScreen = LAUNCHER_SCREEN_CONTRACTS;
    }
    if (pszScreen && SDL_strcasecmp(pszScreen, "mods") == 0)
        s_Launcher.eScreen = LAUNCHER_SCREEN_MODS;
    const char *pszMode = pszScreen ? 0 : ModManagerLaunchGamemode();
    if (pszScreen && SDL_strcasecmp(pszScreen, "mode") == 0)
        pszMode = pszTab;
    for (int32 i = 0; pszMode && pszMode[0] && i < ModManagerCount(); i++) {
        const SModInfo *pMod = ModManagerLauncherMode(i);
        if (pMod && SDL_strcasecmp(pMod->szGamemodeId, pszMode) == 0) {
            ReadLauncherPage(pMod, 0);
            break;
        }
    }
    // randomiser:customise opens its Customise page.
    if (pszScreen && SDL_strcasecmp(pszScreen, "randomiser") == 0 && ModManagerMenuGamemode()) {
        s_Launcher.eScreen = LAUNCHER_SCREEN_RANDOMISER;
        nav.bRandomiserCustomise = pszTab && SDL_strcasecmp(pszTab, "customise") == 0;
    }
    if (const char *pszMission = SDL_getenv("OPENBLOOD_LAUNCHER_MISSION"))
        s_iMission = SDL_max(CliResolveMissionIndex(pszMission), static_cast<int>(LEVEL_M01));
    if (pszScreen && (SDL_strcasecmp(pszScreen, "bindings") == 0 || SDL_strcasecmp(pszScreen, "buttons_defaults") == 0)) {
        s_Launcher.eScreen = LAUNCHER_SCREEN_SETTINGS;
        nav.lTab = TAB_BUTTONS;
    }
    // The touch layout editor, over the controls tab.
    if (pszScreen && SDL_strcasecmp(pszScreen, "touch_layout") == 0 && TouchControlsSupported()) {
        s_Launcher.eScreen = LAUNCHER_SCREEN_SETTINGS;
        nav.lTab = TAB_CONTROLS;
        nav.editingTouchLayout = true;
    }
    // Captures of a long settings tab: the row to choose (and scroll to) first.
    if (Cli.bHasLauncherRow) {
        nav.alTabFocus[nav.lTab] = Cli.lLauncherRow;
        nav.bSettingsInOptions = true;
    } else if (const char *pszRow = SDL_getenv("OPENBLOOD_LAUNCHER_ROW")) {
        // "back": the header's BACK, as Up from the top reaches it.
        nav.bBackFocused = SDL_strcasecmp(pszRow, "back") == 0;
        nav.alTabFocus[nav.lTab] = SDL_max(SDL_atoi(pszRow), 0);
        // Another page (contracts, mods, randomiser): its row.
        if (s_Launcher.eScreen != LAUNCHER_SCREEN_SETTINGS)
            nav.alFocus[s_Launcher.eScreen] = SDL_max(SDL_atoi(pszRow), 0);
        nav.bSettingsInOptions = !nav.bBackFocused;
        s_Page.bScrollToFocus = true;
    }
    // Test runs: OPENBLOOD_LAUNCHER_PLAY=1 presses Play, =quick starts the mission that
    // OPENBLOOD_LAUNCHER_MISSION picks as QUICK START does, =randomiser presses the
    // Randomiser page's Play. Neither saves the settings,
    // so a scripted run leaves the player's obm.config.json as it was.
    // A comma list (1,quick) gives each return to the launcher the next entry,
    // the last one from then on (OPENBLOOD_RETURN_TO_LAUNCHER).
    const char *pszPlay = SDL_getenv("OPENBLOOD_LAUNCHER_PLAY");
    static int32 s_lScriptedRuns;
    bool bQuickPlay = false;
    bool bRandomiser = false;
    if (pszPlay) {
        const char *pszEntry = pszPlay;
        for (int32 i = 0; i != s_lScriptedRuns; i++) {
            const char *pszComma = SDL_strchr(pszEntry, ',');
            if (!pszComma)
                break;
            pszEntry = pszComma + 1;
        }
        bQuickPlay = SDL_strncmp(pszEntry, "quick", 5) == 0;
        bRandomiser = SDL_strncmp(pszEntry, "randomiser", 10) == 0;
        s_lScriptedRuns++;
    }
    const bool bScriptedPlay = pszPlay && CanPlay();
    // The first-run choice of defaults: for a new config, not over a scripted
    // run or a capture of another screen; --launcher defaults shows it anyway
    // (with --launcher-row 0 or 1 choosing the card first focused).
    const bool bAskDefaults = pszScreen && SDL_strcasecmp(pszScreen, "defaults") == 0;
    nav.bChooseDefaults = false;
    if (bAskDefaults || (!Settings().bDefaultsChosen && !s_Launcher.pszCapturePath && !pszScreen && !(pszTab && pszTab[0]) && !pszPlay))
        OpenDefaultsChoice(false);
    // The Buttons tab's reset, Vanilla PC or Modern.
    if (pszScreen && SDL_strcasecmp(pszScreen, "buttons_defaults") == 0)
        OpenButtonsDefaultsChoice();
    if (bAskDefaults && Cli.bHasLauncherRow) {
        nav.lDefaultsFocus = SDL_clamp(Cli.lLauncherRow, 0, DEFAULTS_COUNT - 1);
        for (int32 i = 0; i != DEFAULTS_COUNT; i++)
            nav.afDefaultsCover[i] = i == nav.lDefaultsFocus ? 1.0f : 0.0f;
    }
    if (bScriptedPlay && bRandomiser)
        StartRandomiser(false);
    else if (bScriptedPlay)
        StartGame(bQuickPlay);
    const char *pszFrames = SDL_getenv("OPENBLOOD_LAUNCHER_FRAMES");
    s_Launcher.lFramesLeft = pszFrames ? SDL_strtoll(pszFrames, 0, 10) : -1;
    const char *pszPerf = SDL_getenv("OPENBLOOD_PERF_LOG");
    s_Launcher.lPerfEvery = pszPerf ? static_cast<uint32>(SDL_max(SDL_atoi(pszPerf), 1)) : 0;
    if (SDL_getenv("OPENBLOOD_LAUNCHER_UNCAPPED") && s_Launcher.bCanDisableVSync) {
        const SDL_GPUPresentMode Mode = SDL_WindowSupportsGPUPresentMode(s_Launcher.pDevice, s_Launcher.pWindow, SDL_GPU_PRESENTMODE_IMMEDIATE)
            ? SDL_GPU_PRESENTMODE_IMMEDIATE
            : SDL_GPU_PRESENTMODE_MAILBOX;
        SDL_SetGPUSwapchainParameters(s_Launcher.pDevice, s_Launcher.pWindow, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, Mode);
    }
    s_Launcher.lPerfStartNs = SDL_GetTicksNS();
    while (s_Launcher.bRunning) {
        if (s_Launcher.lFramesLeft >= 0 && s_Launcher.lFramesLeft-- == 0) {
            s_Launcher.bRunning = false;
            break;
        }
        const Uint64 lFrameStartNs = SDL_GetTicksNS();
        bool capturing = s_Launcher.lCaptureSlot != CAPTURE_NONE;
        // ImGui consumes Back for a popup or active editor during NewFrame.
        // Remember its owner before that happens so one press pops one level.
        s_Launcher.blockBack = capturing || s_Launcher.dialogOpen || ImGui::IsAnyItemActive() ||
            ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
        if (capturing && SDL_GetTicks() >= s_Launcher.captureDeadline)
            StopCapture();

        ProcessEvents();
        PollDialog();
        DebugServerLauncherFrame();
        if (SDL_GetWindowFlags(s_Launcher.pWindow) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(16);
            continue;
        }
        RenderFrame();
        if (s_Launcher.lPerfEvery) {
            const Uint64 lNowNs = SDL_GetTicksNS();
            s_Launcher.lPerfWorstNs = SDL_max(s_Launcher.lPerfWorstNs, lNowNs - lFrameStartNs);
            if (++s_Launcher.lPerfFrames == s_Launcher.lPerfEvery) {
                const double fFrames = static_cast<double>(s_Launcher.lPerfFrames);
                const double fFrameMs = static_cast<double>(lNowNs - s_Launcher.lPerfStartNs) / 1e6 / fFrames;
                const double fWaitMs = static_cast<double>(s_Launcher.lPerfWaitNs) / 1e6 / fFrames;
                SDL_Log("launcher perf: %u frames, %.2f ms a frame (%.1f fps, worst %.2f), wait %.2f, cpu %.2f ms, screen %d", s_Launcher.lPerfFrames, fFrameMs,
                    1000.0 / fFrameMs, static_cast<double>(s_Launcher.lPerfWorstNs) / 1e6, fWaitMs, fFrameMs - fWaitMs, static_cast<int>(s_Launcher.eScreen));
                s_Launcher.lPerfFrames = 0;
                s_Launcher.lPerfWaitNs = 0;
                s_Launcher.lPerfWorstNs = 0;
                s_Launcher.lPerfStartNs = lNowNs;
            }
        }
    }
    if (!bScriptedPlay && !s_Launcher.pszCapturePath && !pszFrames)
        SettingsSave();
    nav.pConfirmRow = 0;
    ModJsonFree(nav.pLuaPage);
    nav.pLuaPage = 0;
    nav.pPageMod = 0;
    Close(s_Launcher.bPlay);
    return s_Launcher.bPlay;
}

namespace LauncherUI {

// The launcher's settings over the game. The game's Options entries open them
// in place of its own options menus (ZOpenLauncherSettings,
// guixmlreaderoverridesdl.cpp). They draw in their own ImGui context, on the
// game's device and window, after the game's picture and the debug overlay.
// While they are open the game reads no input: DebugUiIsOpen and
// DebugUiWantsKeyboard answer true, and the pad's update reads nothing.
// Closing them saves the settings and gives the game the ones it took at
// startup and keeps (LauncherSettingsClose).

// Makes the overlay's context current for its lifetime.
struct SOverlayContext {
    ImGuiContext *pPrevious;
    SOverlayContext() : pPrevious(ImGui::GetCurrentContext()) { ImGui::SetCurrentContext(s_Overlay.pContext); }
    ~SOverlayContext() { ImGui::SetCurrentContext(pPrevious); }
};

} // namespace LauncherUI

void LauncherSettingsInitialize(SDL_GPUDevice *pDevice, SDL_Window *pWindow, SDL_GPUTextureFormat Format)
{
    s_Overlay.pDevice = pDevice;
    s_Overlay.pWindow = pWindow;
    s_Overlay.Format = Format;
}

void LauncherSettingsShutdown()
{
    if (s_Overlay.pContext) {
        SDL_WaitForGPUIdle(s_Overlay.pDevice);
        {
            SOverlayContext Context;
            ImGui_ImplSDLGPU3_Shutdown();
            ImGui_ImplSDL3_Shutdown();
        }
        ImGui::DestroyContext(s_Overlay.pContext);
        CloseGamepads();
    }
    SDL_zero(s_Overlay);
}

bool LauncherSettingsOpen()
{
    if (!s_Overlay.pDevice || !s_Overlay.pWindow || s_Overlay.bOpen)
        return s_Overlay.bOpen;
    if (!s_Overlay.pContext) {
        ImGuiContext *pPrevious = ImGui::GetCurrentContext();
        s_Overlay.pContext = CreateImGui(s_Overlay.pDevice, s_Overlay.pWindow, s_Overlay.Format);
        ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, 0, 0);
        s_Overlay.pBoldFont = s_Launcher.pBoldFont;
        s_Overlay.pHeavyFont = s_Launcher.pHeavyFont;
        ImGui::SetCurrentContext(pPrevious);
    }
    SOverlayContext Context;
    s_Launcher.pDevice = s_Overlay.pDevice;
    s_Launcher.pWindow = s_Overlay.pWindow;
    s_Launcher.pBoldFont = s_Overlay.pBoldFont;
    s_Launcher.pHeavyFont = s_Overlay.pHeavyFont;
    s_Launcher.bCanDisableVSync = GpuCanDisableVSync(s_Overlay.pDevice, s_Overlay.pWindow);
    s_Launcher.eScreen = LAUNCHER_SCREEN_SETTINGS;
    // Drawn as a page entered: the display modes are read, the focus scrolled to.
    s_Launcher.lastDrawn = LAUNCHER_SCREEN_MAIN;
    s_Launcher.dialogOpen = false;
    StopCapture();
    s_FocusAnim = SFocusHighlightAnim();
    nav.bSettingsInOptions = false;
    nav.bBackFocused = false;
    nav.bChooseDefaults = false;
    nav.editingTouchLayout = false;
    s_lDraggingSliderRow = -1;
    s_Overlay.bOpen = true;
    s_Page.touch = {};
    s_Overlay.bWaitRelease = false;
    s_Overlay.bVSyncAtOpen = Settings().bVSync;
    if (nav.lTab >= SettingsTabCount())
        nav.lTab = TAB_DISPLAY;
    RefreshGamepads();
    SDL_Log("launcher: settings opened over the game");
    return true;
}

bool LauncherSettingsIsOpen()
{
    return s_Overlay.bOpen;
}

bool LauncherSettingsTakesInput()
{
    return s_Overlay.bOpen || s_Overlay.bWaitRelease;
}

namespace LauncherUI {

// Saves the settings and gives the game those it took at startup.
static void LauncherSettingsClose()
{
    s_Overlay.bOpen = false;
    s_Overlay.bWaitRelease = true;
    StopCapture();
    SettingsSave();
    ModManagerSave();
    DefaultOptionsApplySettings();
    InputApplySettings();
    FrameRateApplySettings();
    g_fPortDrawDistanceScale = static_cast<float>(Settings().lDrawDistance);
    if (Settings().bVSync != s_Overlay.bVSyncAtOpen)
        GpuApplyPresentMode(s_Overlay.pDevice, s_Overlay.pWindow);
    SDL_Log("launcher: settings closed");
}

} // namespace LauncherUI

bool LauncherSettingsProcessEvent(const SDL_Event &Event)
{
    if (!s_Overlay.bOpen)
        return false;
    SOverlayContext Context;
    if (Event.type == SDL_EVENT_GAMEPAD_ADDED || Event.type == SDL_EVENT_GAMEPAD_REMOVED)
        RefreshGamepads();
    if (Event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
        (Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) &&
        SDL_abs(Event.gaxis.value) > MENU_STICK_THRESHOLD)
        s_Launcher.activePad = Event.gaxis.which;
    if (Event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
        s_Launcher.activePad = Event.gbutton.which;
    ProcessMenuEvent(Event);
    // The input is the settings'; window, display and device events still
    // reach the game.
    switch (Event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_EDITING:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
    case SDL_EVENT_JOYSTICK_BALL_MOTION:
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED:
        return true;
    default:
        return false;
    }
}

void LauncherSettingsBeginFrame()
{
    if (s_Overlay.bWaitRelease && !s_Overlay.bOpen) {
        SOverlayContext Context;
        if (!AnyInputHeld())
            s_Overlay.bWaitRelease = false;
    }
    if (!s_Overlay.bOpen)
        return;
    SOverlayContext Context;
    const bool bCapturing = s_Launcher.lCaptureSlot != CAPTURE_NONE;
    s_Launcher.blockBack = bCapturing || s_Launcher.dialogOpen || ImGui::IsAnyItemActive() ||
        ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    if (bCapturing && SDL_GetTicks() >= s_Launcher.captureDeadline)
        StopCapture();
    BeginLauncherFrame();
    DrawFrame();
    ImGui::Render();
    s_Overlay.bFrameReady = true;
    // Back from the settings is the main menu in the launcher; over the game
    // it closes them.
    if (s_Launcher.eScreen != LAUNCHER_SCREEN_SETTINGS)
        LauncherSettingsClose();
}

void LauncherSettingsRender(SDL_GPUCommandBuffer *pCommands, SDL_GPUTexture *pTarget)
{
    if (!s_Overlay.bFrameReady || !pCommands || !pTarget)
        return;
    s_Overlay.bFrameReady = false;
    SOverlayContext Context;
    ImDrawData *pDrawData = ImGui::GetDrawData();
    if (!pDrawData || pDrawData->CmdListsCount == 0)
        return;
    ImGui_ImplSDLGPU3_PrepareDrawData(pDrawData, pCommands);
    SDL_GPUColorTargetInfo Target;
    SDL_zero(Target);
    Target.texture = pTarget;
    Target.load_op = SDL_GPU_LOADOP_LOAD;
    Target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCommands, &Target, 1, 0);
    if (!pPass)
        return;
    ImGui_ImplSDLGPU3_RenderDrawData(pDrawData, pCommands, pPass);
    SDL_EndGPURenderPass(pPass);
}
