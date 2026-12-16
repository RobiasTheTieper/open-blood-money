#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/zwindows/xmlinterface/system/_sdl/defaultoptionssdl.h"

namespace LauncherUI {

// The first-run choice between the PC version's settings and Reprisal's
// (launcher.defaults_chosen), also opened by Choose default settings on the
// Gameplay tab. It takes the whole launcher until answered and presses HUD
// style's matching hidden action (pc_defaults or reprisal_defaults). The PC's
// is chosen first on a desktop, Reprisal's on a phone or tablet.
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
static const int32 DEFAULTS_SUGGESTED = DEFAULTS_REPRISAL;
#else
static const int32 DEFAULTS_SUGGESTED = DEFAULTS_PC;
#endif

struct SDefaultsChoice {
    const char *pszTitle;
    const char *pszBlurb;
    const char *apszPoints[DEFAULTS_POINTS];
    // The openblood.hud_style action that applies it.
    const char *pszAction;
};

static const SDefaultsChoice s_aDefaultsChoices[DEFAULTS_COUNT] = {
    { "CLASSIC", "Blood Money as it played on PC, made for keyboard and mouse.",
        { "The original HUD", "The original controls and aiming", "No Instinct or highlighted objects", "The original weapon handling" },
        "pc_defaults" },
    { "MODERN", "Reprisal's controls and HUD, made for controllers and touch.",
        { "Reprisal's HUD with a live minimap", "Shoulder camera and lock-on aim assist", "Instinct and highlighted interactions",
            "Ammo hot-swap and a scaled last stand" },
        "reprisal_defaults" },
};

// The Buttons tab's reset: the keyboard and mouse and controller layouts, and
// every binding at its default.
static const SDefaultsChoice s_aButtonsChoices[DEFAULTS_COUNT] = {
    { "CLASSIC", "Blood Money's controls as the PC version has them.",
        { "The PC version's keys and mouse", "The original controller layout", "Every binding at its default", "Rebind anything afterwards" },
        0 },
    { "MODERN", "Reprisal's controls, with keyboard and mouse to match.",
        { "Right click aims, left click fires", "The wheel opens the inventory", "E, F, Space and R: tap or hold", "Reprisal's controller layout" },
        0 },
};

// Opens the picker with the card for the current setup focused: Modern while
// the Reprisal HUD is chosen, otherwise the device's suggestion on first run
// and Classic from Settings.
static const SDefaultsChoice *DefaultsChoices()
{
    return nav.bDefaultsButtons ? s_aButtonsChoices : s_aDefaultsChoices;
}

// Opens the Buttons tab's reset with the layout in use focused.
void OpenButtonsDefaultsChoice()
{
    nav.bChooseDefaults = true;
    nav.bDefaultsButtons = true;
    nav.bDefaultsCancellable = true;
    nav.lDefaultsFocus = BuiltinModOption("openblood.reprisal_aim", "modern_kbm") ? DEFAULTS_REPRISAL : DEFAULTS_PC;
    for (int32 i = 0; i != DEFAULTS_COUNT; i++)
        nav.afDefaultsCover[i] = i == nav.lDefaultsFocus ? 1.0f : 0.0f;
}

void OpenDefaultsChoice(bool bCancellable)
{
    nav.bChooseDefaults = true;
    nav.bDefaultsButtons = false;
    nav.bDefaultsCancellable = bCancellable;
    nav.lDefaultsFocus = bCancellable ? DEFAULTS_PC : DEFAULTS_SUGGESTED;
    if (bCancellable && ModManagerSettingChoiceIs("openblood.hud_style", "style", "Reprisal"))
        nav.lDefaultsFocus = DEFAULTS_REPRISAL;
    for (int32 i = 0; i != DEFAULTS_COUNT; i++)
        nav.afDefaultsCover[i] = i == nav.lDefaultsFocus ? 1.0f : 0.0f;
}

static float DefaultsBlurbHeight(const SDefaultsChoice &C, float fW)
{
    return BodyFont()->CalcTextSizeA(Scaled(18.0f), FLT_MAX, fW - Scaled(32.0f) * 2.0f, C.pszBlurb).y;
}

// One choice's card; returns its height. With no draw list it only measures.
// fBlurbH, the tallest card's description, keeps both cards' points level.
static float DefaultsCard(ImDrawList *pDraw, const SDefaultsChoice &C, const ImVec2 &Min, float fW, float fH, float fBlurbH, float fCover)
{
    const float fPad = Scaled(32.0f);
    const float fInner = fW - fPad * 2.0f;
    const float fTitleSize = Scaled(46.0f);
    const float fBlurbSize = Scaled(18.0f);
    const float fPointSize = Scaled(17.0f);
    const float fPointStride = Scaled(31.0f);
    const ImU32 lInk = LerpColor(COLOR_TEXT, COLOR_ON_RED, fCover);
    const ImU32 lBody = LerpColor(COLOR_BODY, COLOR_ON_RED, fCover);
    if (pDraw) {
        const ImVec2 Max(Min.x + fW, Min.y + fH);
        if (fCover > 0.0f)
            pDraw->AddRectFilled(Min, Max, LerpColor(IM_COL32(206, 12, 36, 0), COLOR_RED, fCover));
        else if (ImGui::IsMouseHoveringRect(Min, Max))
            pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
        pDraw->AddRect(Min, Max, LerpColor(COLOR_TEXT, COLOR_RED, fCover), 0.0f, 0, Scaled(1.6f));
    }
    float y = Min.y + fPad - Scaled(4.0f);
    if (pDraw)
        StyledTextAt(pDraw, fTitleSize, ImVec2(Min.x + fPad - Scaled(1.5f), y), lInk, C.pszTitle, WEIGHT_HEAVY);
    y += TextSize(HeavyFont(), fTitleSize, C.pszTitle).y + Scaled(10.0f);
    if (pDraw)
        pDraw->AddText(BodyFont(), fBlurbSize, ImVec2(Min.x + fPad, y), lBody, C.pszBlurb, 0, fInner);
    y += fBlurbH + Scaled(20.0f);
    for (int32 i = 0; i != DEFAULTS_POINTS; i++) {
        if (pDraw) {
            const float fBullet = Scaled(6.0f);
            const float fBulletY = y + (fPointSize - fBullet) * 0.5f + Scaled(1.0f);
            pDraw->AddRectFilled(ImVec2(Min.x + fPad, fBulletY), ImVec2(Min.x + fPad + fBullet, fBulletY + fBullet), lInk);
            StyledTextAt(pDraw, fPointSize, ImVec2(Min.x + fPad + Scaled(20.0f), y), lInk, C.apszPoints[i], WEIGHT_BOLD);
        }
        y += fPointStride;
    }
    y += fPad - (fPointStride - fPointSize);
    return y - Min.y;
}

static void ApplyDefaultsChoice(int32 lChoice)
{
    if (nav.bDefaultsButtons) {
        const bool bModern = lChoice == DEFAULTS_REPRISAL;
        SettingsDefaultBindings(&Settings());
        ModManagerBindingsReset();
        ModManagerSetSettingByKey("openblood.reprisal_aim", "modern", bModern, 0.0, 0, 0);
        ModManagerSetSettingByKey("openblood.reprisal_aim", "modern_kbm", bModern, 0.0, 0, 0);
        SDL_Log("launcher: buttons reset to the %s defaults", bModern ? "modern" : "vanilla PC");
        SettingsSave();
        nav.bChooseDefaults = false;
        return;
    }
    const SDefaultsChoice &C = s_aDefaultsChoices[SDL_clamp(lChoice, 0, DEFAULTS_COUNT - 1)];
    if (ModManagerActivateByKey("openblood.hud_style", C.pszAction))
        SDL_Log("launcher: first run chose %s", C.pszAction);
    else
        SDL_Log("launcher: first run could not apply %s", C.pszAction);
    Settings().bDefaultsChosen = true;
    SettingsSave();
    nav.bChooseDefaults = false;
}

void DrawDefaultsChoice(const ImVec2 &Origin, const ImVec2 &Area)
{
    ImGui::GetBackgroundDrawList()->AddRectFilled(Origin, ImVec2(Origin.x + Area.x, Origin.y + Area.y), COLOR_BG);
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fMargin = SDL_clamp(Area.x * 0.048f, Scaled(28.0f), Scaled(92.0f));
    const float fLeft = Origin.x + fMargin;
    const float fAvail = Area.x - fMargin * 2.0f;
    DrawMainEyebrow(Origin, Area, fMargin);

    float y = Origin.y + SDL_max(Area.y * 0.165f, Scaled(108.0f));
    const char *pszHeading = nav.bDefaultsButtons ? "RESET BUTTONS" : "CHOOSE DEFAULT SETTINGS";
    const float fHeadSize = Scaled(72.0f);
    StyledTextAt(pDraw, fHeadSize, ImVec2(fLeft - Scaled(3.0f), y), COLOR_TEXT, pszHeading, WEIGHT_HEAVY);
    y += TextSize(HeavyFont(), fHeadSize, pszHeading).y + Scaled(12.0f);
    const char *pszIntro = nav.bDefaultsButtons
        ? "Choose the layouts for keyboard and mouse and for controllers. Every key and button goes back to its default.\n"
          "Any of them can be rebound afterwards."
        : "Play with the vanilla PC settings or enable the modern controls and features from the Reprisal release.\n"
          "This can be changed at any time in the launcher settings.";
    const float fIntroSize = Scaled(19.0f);
    const float fIntroW = SDL_min(fAvail, Scaled(1100.0f));
    pDraw->AddText(BodyFont(), fIntroSize, ImVec2(fLeft, y), COLOR_BODY, pszIntro, 0, fIntroW);
    y += BodyFont()->CalcTextSizeA(fIntroSize, FLT_MAX, fIntroW, pszIntro).y + Scaled(40.0f);

    // Side by side when there is room, else one above the other.
    const float fGap = Scaled(28.0f);
    const bool bSideBySide = fAvail >= Scaled(860.0f);
    const float fCardW = SDL_min(bSideBySide ? (fAvail - fGap) * 0.5f : fAvail, Scaled(600.0f));
    float fBlurbH = 0.0f;
    for (int32 i = 0; i != DEFAULTS_COUNT; i++)
        fBlurbH = SDL_max(fBlurbH, DefaultsBlurbHeight(DefaultsChoices()[i], fCardW));
    const float fCardH = DefaultsCard(0, DefaultsChoices()[0], ImVec2(0.0f, 0.0f), fCardW, 0.0f, fBlurbH, 0.0f);
    ImVec2 aMin[DEFAULTS_COUNT];
    aMin[0] = ImVec2(fLeft, y);
    aMin[1] = bSideBySide ? ImVec2(fLeft + fCardW + fGap, y) : ImVec2(fLeft, y + fCardH + fGap);

    int32 lChosen = -1;
    for (int32 i = 0; i != DEFAULTS_COUNT; i++) {
        ImGui::SetCursorScreenPos(aMin[i]);
        ImGui::PushID(i);
        ImGui::InvisibleButton("##defaults", ImVec2(fCardW, fCardH));
        const bool bHovered = ImGui::IsItemHovered();
        const bool bClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImGui::PopID();
        if (bHovered && (s_Input.bMouseMoved || bClicked))
            nav.lDefaultsFocus = i;
        if (bClicked)
            lChosen = i;
    }
    if (s_Input.bLeft || s_Input.bUp)
        nav.lDefaultsFocus = DEFAULTS_PC;
    if (s_Input.bRight || s_Input.bDown)
        nav.lDefaultsFocus = DEFAULTS_REPRISAL;
    nav.lDefaultsFocus = SDL_clamp(nav.lDefaultsFocus, 0, DEFAULTS_COUNT - 1);
    if (lChosen < 0 && s_Input.bAccept)
        lChosen = nav.lDefaultsFocus;

    // The crimson fill eases between the cards as the focus moves.
    const float fDt = SDL_clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    const float fAlpha = s_Launcher.pszCapturePath ? 1.0f : 1.0f - SDL_expf(-20.0f * fDt);
    for (int32 i = 0; i != DEFAULTS_COUNT; i++) {
        const float fTarget = i == nav.lDefaultsFocus ? 1.0f : 0.0f;
        nav.afDefaultsCover[i] += (fTarget - nav.afDefaultsCover[i]) * fAlpha;
        if (SDL_fabsf(fTarget - nav.afDefaultsCover[i]) < 0.01f)
            nav.afDefaultsCover[i] = fTarget;
        DefaultsCard(pDraw, DefaultsChoices()[i], aMin[i], fCardW, fCardH, fBlurbH, nav.afDefaultsCover[i]);
    }

    // Footer: confirm, and back when opened from Settings.
    const float fCentreY = Origin.y + Area.y - Scaled(52.0f);
    const bool bPad = s_Launcher.activePad != 0;
    const SPrompt Confirm = { PROMPT_TEXT, bPad ? PadLabel(SDL_GAMEPAD_BUTTON_SOUTH) : "Enter", "CONFIRM" };
    const SPrompt BackPrompt = { PROMPT_TEXT, bPad ? PadLabel(SDL_GAMEPAD_BUTTON_EAST) : "Esc", "BACK" };
    const float fPromptGap = Scaled(28.0f);
    const float fConfirmW = PromptWidth(Confirm);
    const float fBackW = nav.bDefaultsCancellable ? PromptWidth(BackPrompt) + fPromptGap : 0.0f;
    const float fConfirmX = Origin.x + Area.x - fMargin - fBackW - fConfirmW;
    ImGui::SetCursorScreenPos(ImVec2(fConfirmX - Scaled(4.0f), fCentreY - Scaled(18.0f)));
    ImGui::InvisibleButton("##defaults_confirm", ImVec2(fConfirmW + Scaled(8.0f), Scaled(36.0f)));
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && lChosen < 0)
        lChosen = nav.lDefaultsFocus;
    DrawPrompt(pDraw, fConfirmX, fCentreY, Confirm);
    bool bBack = nav.bDefaultsCancellable && s_Input.bBack;
    if (nav.bDefaultsCancellable) {
        const float fBackX = fConfirmX + fConfirmW + fPromptGap;
        ImGui::SetCursorScreenPos(ImVec2(fBackX - Scaled(4.0f), fCentreY - Scaled(18.0f)));
        ImGui::InvisibleButton("##defaults_back", ImVec2(fBackW - fPromptGap + Scaled(8.0f), Scaled(36.0f)));
        bBack = bBack || ImGui::IsItemClicked(ImGuiMouseButton_Left);
        DrawPrompt(pDraw, fBackX, fCentreY, BackPrompt);
    }

    if (lChosen >= 0)
        ApplyDefaultsChoice(lChosen);
    else if (bBack)
        nav.bChooseDefaults = false;
}

} // namespace LauncherUI
