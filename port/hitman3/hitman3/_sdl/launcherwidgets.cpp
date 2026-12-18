#include "hitman3/hitman3/_sdl/launchermodelsdl.h"
#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "engine/system/_sdl/portstring.h"

namespace LauncherUI {

// A row's help over the game, for a setting the game takes only at startup.
// Each call has its own buffer for the frame, as the page keeps the focused
// row's text until it draws the footer.
const char *RestartHelp(const char *pszHelp)
{
    if (!s_Overlay.bOpen)
        return pszHelp;
    static char s_aszHelp[4][512];
    static uint32 s_lNext;
    char *pszOut = s_aszHelp[s_lNext++ % SDL_arraysize(s_aszHelp)];
    SDL_snprintf(pszOut, sizeof(s_aszHelp[0]), "%s Takes effect the next time the game starts.", pszHelp);
    return pszOut;
}

// lColor with its alpha replaced.
ImU32 WithAlpha(ImU32 lColor, int iAlpha)
{
    return (lColor & ~IM_COL32_A_MASK) | (static_cast<ImU32>(SDL_clamp(iAlpha, 0, 255)) << IM_COL32_A_SHIFT);
}

// The backdrop: the theme's paper. On the main menu when the 3D Dual
// Silverballers are ready, LauncherModelDraw clears to the same colour and
// draws the 3D model behind ImGui, so skip the opaque 2D fill here.
void DrawBackdrop(const ImVec2 &origin, const ImVec2 &size)
{
    if (size.x <= 0 || size.y <= 0)
        return;
    if (s_Launcher.eScreen == LAUNCHER_SCREEN_MAIN && LauncherModelReady())
        return;
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), COLOR_BG);
}

void SetFocusTarget(const ImVec2 &Min, const ImVec2 &Max, bool bClip, const ImVec2 &ClipMin,
    const ImVec2 &ClipMax)
{
    s_FocusAnim.fTargetX = Min.x;
    s_FocusAnim.fTargetY = Min.y;
    s_FocusAnim.fTargetW = Max.x - Min.x;
    s_FocusAnim.fTargetH = Max.y - Min.y;
    s_FocusAnim.bHasTarget = true;
    s_FocusAnim.bHasClip = bClip;
    s_FocusAnim.ClipMin = ClipMin;
    s_FocusAnim.ClipMax = ClipMax;
    if (!s_FocusAnim.bInit || s_Launcher.pszCapturePath) {
        s_FocusAnim.bInit = true;
        s_FocusAnim.fX = s_FocusAnim.fTargetX;
        s_FocusAnim.fY = s_FocusAnim.fTargetY;
        s_FocusAnim.fW = s_FocusAnim.fTargetW;
        s_FocusAnim.fH = s_FocusAnim.fTargetH;
        s_FocusAnim.bSteppedThisFrame = true;
        return;
    }
    if (s_FocusAnim.bSteppedThisFrame)
        return;
    s_FocusAnim.bSteppedThisFrame = true;
    const float fDt = SDL_clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    const float fAlpha = 1.0f - SDL_expf(-22.0f * fDt);
    s_FocusAnim.fX += (s_FocusAnim.fTargetX - s_FocusAnim.fX) * fAlpha;
    s_FocusAnim.fY += (s_FocusAnim.fTargetY - s_FocusAnim.fY) * fAlpha;
    s_FocusAnim.fW += (s_FocusAnim.fTargetW - s_FocusAnim.fW) * fAlpha;
    s_FocusAnim.fH += (s_FocusAnim.fTargetH - s_FocusAnim.fH) * fAlpha;
    if (SDL_fabsf(s_FocusAnim.fTargetX - s_FocusAnim.fX) < 0.25f)
        s_FocusAnim.fX = s_FocusAnim.fTargetX;
    if (SDL_fabsf(s_FocusAnim.fTargetY - s_FocusAnim.fY) < 0.25f)
        s_FocusAnim.fY = s_FocusAnim.fTargetY;
    if (SDL_fabsf(s_FocusAnim.fTargetW - s_FocusAnim.fW) < 0.25f)
        s_FocusAnim.fW = s_FocusAnim.fTargetW;
    if (SDL_fabsf(s_FocusAnim.fTargetH - s_FocusAnim.fH) < 0.25f)
        s_FocusAnim.fH = s_FocusAnim.fTargetH;
}

float FocusItemCoverage(const ImVec2 &Min, const ImVec2 &Max, bool bFocused)
{
    if (!s_FocusAnim.bInit || s_Launcher.pszCapturePath)
        return bFocused ? 1.0f : 0.0f;
    const float fOx = SDL_max(0.0f, SDL_min(Max.x, s_FocusAnim.fX + s_FocusAnim.fW) - SDL_max(Min.x, s_FocusAnim.fX));
    const float fOy = SDL_max(0.0f, SDL_min(Max.y, s_FocusAnim.fY + s_FocusAnim.fH) - SDL_max(Min.y, s_FocusAnim.fY));
    const float fArea = (Max.x - Min.x) * (Max.y - Min.y);
    return fArea > 0.0f ? SDL_clamp((fOx * fOy) / fArea, 0.0f, 1.0f) : 0.0f;
}

float Scaled(float fSize)
{
    return fSize * s_Page.fScale;
}

float MenuSize(float fSize, float fPhoneSize)
{
    return Scaled(s_Page.bPhoneMenu ? fPhoneSize : fSize);
}

const char *Ellipsize(ImFont *pFont, float fSize, const char *pszText, float fMaxW)
{
    static char s_szOut[160];
    if (pFont->CalcTextSizeA(fSize, FLT_MAX, 0.0f, pszText).x <= fMaxW)
        return pszText;
    size_t lLen = SDL_min(SDL_strlen(pszText), sizeof(s_szOut) - 4);
    for (; lLen; lLen--) {
        if ((pszText[lLen] & 0xc0) == 0x80)
            continue;
        SDL_memcpy(s_szOut, pszText, lLen);
        while (lLen && s_szOut[lLen - 1] == ' ')
            lLen--;
        SDL_memcpy(s_szOut + lLen, "...", 4);
        if (pFont->CalcTextSizeA(fSize, FLT_MAX, 0.0f, s_szOut).x <= fMaxW)
            return s_szOut;
    }
    return "...";
}

// The text, shortened with "..." where needed, so wrapped at fMaxW it takes
// at most lLines lines.
const char *EllipsizeLines(ImFont *pFont, float fSize, const char *pszText, float fMaxW, int32 lLines)
{
    static char s_szOut[256];
    const float fLineH = pFont->CalcTextSizeA(fSize, FLT_MAX, 0.0f, "Ag").y;
    const float fLimit = fLineH * static_cast<float>(lLines) + fLineH * 0.5f;
    if (pFont->CalcTextSizeA(fSize, FLT_MAX, fMaxW, pszText).y <= fLimit)
        return pszText;
    size_t lLen = SDL_min(SDL_strlen(pszText), sizeof(s_szOut) - 4);
    for (; lLen; lLen--) {
        if ((pszText[lLen] & 0xc0) == 0x80)
            continue;
        SDL_memcpy(s_szOut, pszText, lLen);
        size_t lEnd = lLen;
        while (lEnd && (s_szOut[lEnd - 1] == ' ' || s_szOut[lEnd - 1] == ','))
            lEnd--;
        SDL_memcpy(s_szOut + lEnd, "...", 4);
        if (pFont->CalcTextSizeA(fSize, FLT_MAX, fMaxW, s_szOut).y <= fLimit)
            return s_szOut;
    }
    return "...";
}

ImFont *BodyFont()
{
    return ImGui::GetFont();
}

ImFont *BoldFont()
{
    return s_Launcher.pBoldFont ? s_Launcher.pBoldFont : ImGui::GetFont();
}

ImFont *HeavyFont()
{
    return s_Launcher.pHeavyFont ? s_Launcher.pHeavyFont : BoldFont();
}

void BeginPage(int32 lScreenKey)
{
    s_Page.lCount = 0;
    s_Page.bFocusChanges = false;
    s_Page.bFocusClears = false;
    s_Page.pszHelp = 0;
    s_Page.bPageActive = !nav.bBackFocused && (lScreenKey >= 0 || nav.bSettingsInOptions);
    s_Page.lFocus = lScreenKey >= 0 ? nav.alFocus[lScreenKey] : nav.alTabFocus[nav.lTab];
}

// Moves the focus with Up and Down over the rows that can take it, and keeps
// it for the next visit.
void EndPage(int32 lScreenKey)
{
    const int32 lCount = s_Page.lCount;
    if (lCount > 0) {
        if (s_Page.lFocus >= lCount)
            s_Page.lFocus = lCount - 1;
        int32 lStep = s_Page.bPageActive ? (s_Input.bDown ? 1 : (s_Input.bUp ? -1 : 0)) : 0;
        int32 lFirst = 0;
        while (lFirst < lCount - 1 && lFirst < PAGE_MAX_ROWS && !s_Page.abEnabled[lFirst])
            lFirst++;
        if (lStep < 0 && s_Page.lFocus <= lFirst &&
            (lScreenKey == LAUNCHER_SCREEN_MODS || lScreenKey == LAUNCHER_SCREEN_CONTRACTS || lScreenKey == LAUNCHER_SCREEN_RANDOMISER || lScreenKey == LAUNCHER_SCREEN_LUA)) {
            nav.bBackFocused = true;
            lStep = 0;
        }
        if (lStep) {
            int32 lNext = s_Page.lFocus;
            for (int32 i = 0; i != lCount; i++) {
                lNext = (lNext + lStep + lCount) % lCount;
                if (lNext < PAGE_MAX_ROWS && s_Page.abEnabled[lNext])
                    break;
            }
            s_Page.lFocus = lNext;
            s_Page.bScrollToFocus = true;
        }
    }
    if (lScreenKey >= 0)
        nav.alFocus[lScreenKey] = s_Page.lFocus;
    else
        nav.alTabFocus[nav.lTab] = s_Page.lFocus;
}

void TextAt(ImDrawList *pDraw, ImFont *pFont, float fSize, const ImVec2 &Position, ImU32 lColor, const char *pszText)
{
    pDraw->AddText(pFont ? pFont : ImGui::GetFont(), fSize, Position, lColor, pszText);
}

ImVec2 TextSize(ImFont *pFont, float fSize, const char *pszText)
{
    return (pFont ? pFont : ImGui::GetFont())->CalcTextSizeA(fSize, FLT_MAX, 0.0f, pszText);
}

static ImFont *FontForWeight(int32 lWeight)
{
    if (lWeight == WEIGHT_HEAVY)
        return HeavyFont();
    if (lWeight == WEIGHT_BOLD)
        return BoldFont();
    return BodyFont();
}

ImU32 LerpColor(ImU32 lA, ImU32 lB, float t)
{
    t = SDL_clamp(t, 0.0f, 1.0f);
    const int r = static_cast<int>((lA & 0xFF) + (static_cast<int>(lB & 0xFF) - static_cast<int>(lA & 0xFF)) * t + 0.5f);
    const int g = static_cast<int>(((lA >> 8) & 0xFF) + (static_cast<int>((lB >> 8) & 0xFF) - static_cast<int>((lA >> 8) & 0xFF)) * t + 0.5f);
    const int b = static_cast<int>(((lA >> 16) & 0xFF) + (static_cast<int>((lB >> 16) & 0xFF) - static_cast<int>((lA >> 16) & 0xFF)) * t + 0.5f);
    const int a = static_cast<int>(((lA >> 24) & 0xFF) + (static_cast<int>((lB >> 24) & 0xFF) - static_cast<int>((lA >> 24) & 0xFF)) * t + 0.5f);
    return IM_COL32(r, g, b, a);
}

// Native Inter weights: Medium (regular), Bold (labels/values/keycaps), Display Black (heavy).
void StyledTextAt(ImDrawList *pDraw, float fSize, const ImVec2 &Pos, ImU32 lColor, const char *pszText, int32 lWeight)
{
    pDraw->AddText(FontForWeight(lWeight), fSize, Pos, lColor, pszText);
}

float TrackedTextWidth(float fSize, const char *pszText, float fTracking, int32 lWeight)
{
    ImFont *pFont = FontForWeight(lWeight);
    float fTotal = 0.0f;
    const char *p = pszText;
    while (*p) {
        const char *pNext = p + 1;
        while ((*pNext & 0xC0) == 0x80)
            pNext++;
        fTotal += pFont->CalcTextSizeA(fSize, FLT_MAX, 0.0f, p, pNext).x;
        if (*pNext)
            fTotal += fTracking;
        p = pNext;
    }
    return fTotal;
}

void TrackedTextAt(ImDrawList *pDraw, float fSize, const ImVec2 &Pos, ImU32 lColor, const char *pszText, float fTracking, int32 lWeight)
{
    ImFont *pFont = FontForWeight(lWeight);
    float x = Pos.x;
    const char *p = pszText;
    char szChar[8];
    while (*p) {
        const char *pNext = p + 1;
        while ((*pNext & 0xC0) == 0x80)
            pNext++;
        const size_t lLen = SDL_min(static_cast<size_t>(pNext - p), sizeof(szChar) - 1);
        SDL_memcpy(szChar, p, lLen);
        szChar[lLen] = 0;
        pDraw->AddText(pFont, fSize, ImVec2(x, Pos.y), lColor, szChar);
        x += pFont->CalcTextSizeA(fSize, FLT_MAX, 0.0f, p, pNext).x + fTracking;
        p = pNext;
    }
}

// Clean stroked chevrons (< and >), matching the White Room UI.
void ChevronLeft(ImDrawList *pDraw, float x, float y, float s, ImU32 lColor, float fThick)
{
    const ImVec2 aPoints[3] = { ImVec2(x + s * 0.45f, y - s), ImVec2(x - s * 0.55f, y), ImVec2(x + s * 0.45f, y + s) };
    pDraw->AddPolyline(aPoints, 3, lColor, ImDrawFlags_None, Scaled(fThick));
}

void ChevronRight(ImDrawList *pDraw, float x, float y, float s, ImU32 lColor, float fThick)
{
    const ImVec2 aPoints[3] = { ImVec2(x - s * 0.45f, y - s), ImVec2(x + s * 0.55f, y), ImVec2(x - s * 0.45f, y + s) };
    pDraw->AddPolyline(aPoints, 3, lColor, ImDrawFlags_None, Scaled(fThick));
}

// Converts ALL-CAPS mod labels (e.g. "PHOTO MODE") into clean Sentence case
// ("Photo mode") while keeping mixed-case labels untouched.
const char *SentenceCase(const char *pszText)
{
    static char s_aszBuffers[4][96];
    static int32 s_lNext;
    if (!pszText)
        return "";
    bool bHasLower = false;
    for (const char *p = pszText; *p; p++) {
        if (*p >= 'a' && *p <= 'z') {
            bHasLower = true;
            break;
        }
    }
    if (bHasLower)
        return pszText;
    char *pszOut = s_aszBuffers[s_lNext];
    s_lNext = (s_lNext + 1) % 4;
    bool bFirstLetter = true;
    size_t i = 0;
    for (; pszText[i] && i + 1 < sizeof(s_aszBuffers[0]); i++) {
        unsigned char c = static_cast<unsigned char>(pszText[i]);
        if (c >= 'A' && c <= 'Z') {
            pszOut[i] = bFirstLetter ? static_cast<char>(c) : static_cast<char>(c + ('a' - 'A'));
            bFirstLetter = false;
        } else {
            pszOut[i] = static_cast<char>(c);
        }
    }
    pszOut[i] = 0;
    return pszOut;
}

static float ValueHalfSpan()
{
    return MenuSize(138.0f, 156.0f);
}

// Mod names and custom option labels can be wider than the space before a value.
static float RowLabelWrap(bool bHasValue)
{
    if (!s_Page.bPhoneMenu || s_Launcher.eScreen == LAUNCHER_SCREEN_SETTINGS)
        return 0.0f;
    return s_Page.fRowWidth - Scaled(58.0f) - (bHasValue ? ValueHalfSpan() * 2.0f : 0.0f);
}

SRow BeginRow(const char *pszLabel, const char *pszHelp, float fHeight, float fFontSize, bool bEnabled, const char *pszSubLabel, bool bHasValue)
{
    SRow Row;
    const int32 lIndex = s_Page.lCount++;
    Row.lIndex = lIndex;
    if (lIndex < PAGE_MAX_ROWS)
        s_Page.abEnabled[lIndex] = bEnabled;
    const float fWidth = s_Page.fRowWidth;
    const float fWrap = RowLabelWrap(bHasValue);
    const ImVec2 Size = BoldFont()->CalcTextSizeA(fFontSize, FLT_MAX, fWrap, pszLabel);
    if (fWrap > 0.0f)
        fHeight = SDL_max(fHeight, Size.y + Scaled(18.0f));
    Row.Min = ImGui::GetCursorScreenPos();
    Row.Max = ImVec2(Row.Min.x + fWidth, Row.Min.y + fHeight);
    Row.bEnabled = bEnabled;
    ImGui::PushID(lIndex);
    ImGui::InvisibleButton("##row", ImVec2(fWidth, fHeight));
    Row.bHovered = ImGui::IsItemHovered();
    Row.bClicked = bEnabled && ImGui::IsItemClicked(ImGuiMouseButton_Left);
    ImGui::PopID();
    if (bEnabled && Row.bHovered && (s_Input.bMouseMoved || Row.bClicked)) {
        s_Page.lFocus = lIndex;
        nav.bBackFocused = false;
        if (!s_Page.bPageActive && s_Launcher.eScreen == LAUNCHER_SCREEN_SETTINGS) {
            nav.bSettingsInOptions = true;
            s_Page.bPageActive = true;
        }
    }
    Row.bFocused = s_Page.bPageActive && bEnabled && s_Page.lFocus == lIndex;
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    if (Row.bFocused) {
        s_Page.pszHelp = pszHelp;
        SDL_strlcpy(s_Page.szFocusLabel, pszLabel, sizeof(s_Page.szFocusLabel));
        SetFocusTarget(Row.Min, Row.Max, s_Page.bInScroll, s_Page.ScrollMin, s_Page.ScrollMax);
        if (s_Page.bScrollToFocus) {
            // Keep the rows after the focused one in view (and the rows before
            // it, moving up), so the list scrolls ahead of the focus.
            const ImVec2 ClipMin = pDraw->GetClipRectMin();
            const ImVec2 ClipMax = pDraw->GetClipRectMax();
            const float fAhead = SDL_min(PAGE_SCROLL_AHEAD_ROWS * fHeight, (ClipMax.y - ClipMin.y - fHeight) * 0.5f);
            const float fScroll = ImGui::GetScrollY();
            if (Row.Min.y - fAhead < ClipMin.y)
                ImGui::SetScrollY(SDL_max(0.0f, fScroll - (ClipMin.y - (Row.Min.y - fAhead))));
            else if (Row.Max.y + fAhead > ClipMax.y)
                ImGui::SetScrollY(fScroll + (Row.Max.y + fAhead - ClipMax.y));
            s_Page.bScrollToFocus = false;
        }
    } else {
        if (Row.bHovered && bEnabled)
            pDraw->AddRectFilled(Row.Min, Row.Max, COLOR_HOVER);
        pDraw->AddLine(ImVec2(Row.Min.x, Row.Max.y), ImVec2(Row.Max.x, Row.Max.y), COLOR_RULE, 1.0f);
    }
    const float fTextY = Row.Min.y + (fHeight - Size.y) * 0.5f;
    const ImVec2 LabelPos(Row.Min.x + Scaled(18.0f), fTextY);
    const float fLabelCover = FocusItemCoverage(LabelPos, ImVec2(LabelPos.x + Size.x, LabelPos.y + Size.y), Row.bFocused);
    const ImU32 lBaseColor = !bEnabled ? COLOR_DISABLED : COLOR_LABEL;
    const ImU32 lColor = LerpColor(lBaseColor, COLOR_ON_RED, fLabelCover);
    pDraw->AddText(BoldFont(), fFontSize, LabelPos, lColor, pszLabel, 0, fWrap);
    if (pszSubLabel) {
        const float fSub = fFontSize * 0.78f;
        const ImVec2 SubSize = TextSize(BodyFont(), fSub, pszSubLabel);
        const ImVec2 SubPos(Row.Min.x + Scaled(28.0f) + Size.x, fTextY + Size.y - SubSize.y - Scaled(1.0f));
        const float fSubCover = FocusItemCoverage(SubPos, ImVec2(SubPos.x + SubSize.x, SubPos.y + SubSize.y), Row.bFocused);
        TextAt(pDraw, BodyFont(), fSub, SubPos, LerpColor(COLOR_MUTED, IM_COL32(255, 255, 255, 195), fSubCover), pszSubLabel);
    }
    return Row;
}

float SettingRowHeight()
{
    // Keep the first two Freelancer offers and the campaign slots together.
    if (s_Page.bPhoneMenu && s_Launcher.eScreen == LAUNCHER_SCREEN_LUA)
        return Scaled(54.0f);
    return MenuSize(52.0f, 60.0f);
}

float SettingFontSize()
{
    return MenuSize(19.0f, 30.0f);
}

// Right-aligned value column inside the table.
float ValueRight(const SRow &Row)
{
    return Row.Max.x - Scaled(22.0f);
}

static const float SLIDER_TRACK = 160.0f;

static float SliderFieldWidth()
{
    return MenuSize(68.0f, 96.0f);
}

// The value on the right of a setting row: fixed-width centered column flanked
// by < and > chevrons so arrows never jump, or a mouse-draggable minimalist
// slider track + value readout.
int32 RowValue(const SRow &Row, const char *pszValue, float fFraction, bool bArrows, float fDefault, bool bOff,
    float *pfDragFraction)
{
    if (pfDragFraction)
        *pfDragFraction = -1.0f;
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    if (SDL_strcmp(pszValue, "OFF") == 0 || SDL_strcmp(pszValue, "NONE") == 0 || SDL_strcmp(pszValue, "DISABLED") == 0)
        bOff = true;
    const float fFont = MenuSize(17.5f, 28.0f);
    const ImVec2 Size = TextSize(BoldFont(), fFont, pszValue);
    const float fCentreY = (Row.Min.y + Row.Max.y) * 0.5f;
    const float fRight = ValueRight(Row);
    const ImU32 lIdleColor = !Row.bEnabled ? COLOR_DISABLED : (bOff ? s_pPalette->lOff : COLOR_VALUE_IDLE);
    if (Row.bFocused && bArrows)
        s_Page.bFocusChanges = true;
    const int32 lPageKey = (static_cast<int32>(s_Launcher.eScreen) << 4) | nav.lTab;
    bool bDraggedThisFrame = false;
    if (fFraction >= 0.0f) {
        // Minimalist slider: thin horizontal bar + right-aligned readout, draggable by mouse.
        const ImVec2 ValPos(fRight - Size.x, fCentreY - Size.y * 0.5f);
        const float fValCover = FocusItemCoverage(ValPos, ImVec2(ValPos.x + Size.x, ValPos.y + Size.y), Row.bFocused);
        StyledTextAt(pDraw, fFont, ValPos, LerpColor(lIdleColor, COLOR_ON_RED, fValCover), pszValue, WEIGHT_BOLD);
        const float fTrackW = Scaled(SLIDER_TRACK);
        const float fTrackRight = fRight - SliderFieldWidth() - Scaled(14.0f);
        const float fTrackLeft = fTrackRight - fTrackW;
        const float fMouseX = ImGui::GetIO().MousePos.x;
        const bool bOverTrack = Row.bHovered && fMouseX >= fTrackLeft - Scaled(12.0f) && fMouseX <= fTrackRight + Scaled(12.0f);
        if (Row.bEnabled && pfDragFraction) {
            const SListTouch &touch = s_Page.touch;
            if (touch.gesture == SListTouch::Horizontal && touch.start.y >= Row.Min.y && touch.start.y < Row.Max.y &&
                touch.start.x >= fTrackLeft - Scaled(12.0f) && touch.start.x <= fTrackRight + Scaled(12.0f)) {
                s_Page.lFocus = Row.lIndex;
                fFraction = *pfDragFraction = SDL_clamp((touch.last.x - fTrackLeft) / fTrackW, 0.0f, 1.0f);
                bDraggedThisFrame = true;
            }
            if (bOverTrack && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                s_lDraggingSliderRow = Row.lIndex;
                s_lDraggingSliderPage = lPageKey;
                s_Page.lFocus = Row.lIndex;
            }
            if (s_lDraggingSliderRow == Row.lIndex && s_lDraggingSliderPage == lPageKey) {
                if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    const float fNewFrac = SDL_clamp((fMouseX - fTrackLeft) / fTrackW, 0.0f, 1.0f);
                    *pfDragFraction = fNewFrac;
                    fFraction = fNewFrac;
                    bDraggedThisFrame = true;
                } else {
                    s_lDraggingSliderRow = -1;
                }
            }
        }
        const float h = Scaled(2.2f);
        const float fFill = fTrackLeft + fTrackW * SDL_clamp(fFraction, 0.0f, 1.0f);
        const float fTrackCover = FocusItemCoverage(ImVec2(fTrackLeft, fCentreY - h), ImVec2(fTrackRight, fCentreY + h), Row.bFocused);
        const ImU32 lTrackBg = LerpColor(COLOR_TRACK, IM_COL32(255, 255, 255, 95), fTrackCover);
        const ImU32 lTrackFill = LerpColor(COLOR_TEXT, COLOR_ON_RED, fTrackCover);
        pDraw->AddRectFilled(ImVec2(fTrackLeft, fCentreY - h), ImVec2(fTrackRight, fCentreY + h), lTrackBg);
        pDraw->AddRectFilled(ImVec2(fTrackLeft, fCentreY - h), ImVec2(fFill, fCentreY + h), lTrackFill);
        if (fDefault >= 0.0f) {
            const float x = fTrackLeft + fTrackW * fDefault;
            pDraw->AddRectFilled(ImVec2(x - Scaled(1.0f), fCentreY - h * 2.4f), ImVec2(x + Scaled(1.0f), fCentreY + h * 2.4f),
                LerpColor(COLOR_MUTED, IM_COL32(255, 255, 255, 190), fTrackCover));
        }
        // Subtle crisp handle pip when focused, hovered over track, or dragging.
        if (Row.bFocused || bOverTrack || bDraggedThisFrame) {
            const float fKnobW = Scaled(2.5f);
            const float fKnobH = Scaled(7.5f);
            pDraw->AddRectFilled(ImVec2(fFill - fKnobW, fCentreY - fKnobH), ImVec2(fFill + fKnobW, fCentreY + fKnobH), lTrackFill);
        }
    } else {
        // Fixed-width centered value column so < and > chevrons always sit in the exact same position.
        const float fHalfSpan = ValueHalfSpan();
        const float fValCentre = fRight - fHalfSpan;
        const float fMaxTextW = fHalfSpan * 2.0f - Scaled(44.0f);
        float fUseFont = fFont;
        ImVec2 DrawSize = Size;
        if (DrawSize.x > fMaxTextW && DrawSize.x > 1.0f) {
            fUseFont = SDL_max(MenuSize(12.0f, 22.0f), fFont * (fMaxTextW / DrawSize.x));
            if (s_Page.bPhoneMenu)
                pszValue = Ellipsize(BoldFont(), fUseFont, pszValue, fMaxTextW);
            DrawSize = TextSize(BoldFont(), fUseFont, pszValue);
        }
        const ImVec2 ValPos(fValCentre - DrawSize.x * 0.5f, fCentreY - DrawSize.y * 0.5f);
        const float fValCover = FocusItemCoverage(ValPos, ImVec2(ValPos.x + DrawSize.x, ValPos.y + DrawSize.y), Row.bFocused);
        StyledTextAt(pDraw, fUseFont, ValPos, LerpColor(lIdleColor, COLOR_ON_RED, fValCover), pszValue, WEIGHT_BOLD);
        if (bArrows && Row.bFocused) {
            const float fArrow = Scaled(6.5f);
            ChevronLeft(pDraw, fValCentre - fHalfSpan + Scaled(8.0f), fCentreY, fArrow, COLOR_ON_RED, 1.7f);
            ChevronRight(pDraw, fValCentre + fHalfSpan - Scaled(8.0f), fCentreY, fArrow, COLOR_ON_RED, 1.7f);
        }
    }
    if (!Row.bEnabled || bDraggedThisFrame)
        return 0;
    if (Row.bClicked) {
        const float fMouseX = ImGui::GetIO().MousePos.x;
        float fSplit = fRight - ValueHalfSpan();
        if (fFraction >= 0.0f) {
            const float fTrackLeft = fRight - SliderFieldWidth() - Scaled(14.0f) - Scaled(SLIDER_TRACK);
            fSplit = fTrackLeft + Scaled(SLIDER_TRACK) * SDL_clamp(fFraction, 0.0f, 1.0f);
        }
        if (bArrows && fMouseX < fSplit)
            return -1;
        return 1;
    }
    if (!Row.bFocused)
        return 0;
    if (s_Input.bLeft && bArrows)
        return -1;
    if (s_Input.bRight && bArrows)
        return 1;
    if (s_Input.bAccept)
        return 1;
    return 0;
}

bool ToggleRow(const char *pszLabel, const char *pszHelp, bool *pbValue, bool bEnabled)
{
    SRow Row = BeginRow(pszLabel, pszHelp, SettingRowHeight(), SettingFontSize(), bEnabled);
    // A row that cannot be changed shows a dash, not a state it does not have.
    if (!RowValue(Row, !bEnabled ? "\xE2\x80\x94" : (*pbValue ? "ON" : "OFF"), -1.0f, true, -1.0f, !*pbValue))
        return false;
    *pbValue = !*pbValue;
    return true;
}

bool ChoiceRow(const char *pszLabel, const char *pszHelp, int32 *plIndex, int32 lCount, const char *const *ppszNames)
{
    SRow Row = BeginRow(pszLabel, pszHelp, SettingRowHeight(), SettingFontSize(), true);
    const int32 lIndex = SDL_clamp(*plIndex, 0, lCount - 1);
    const int32 lDelta = RowValue(Row, ppszNames[lIndex], -1.0f, true);
    if (!lDelta)
        return false;
    *plIndex = (lIndex + lDelta + lCount) % lCount;
    return true;
}

bool IntRow(const char *pszLabel, const char *pszHelp, int32 *plValue, int32 lMin, int32 lMax, int32 lStep, const char *pszFormat,
    const char *pszZero, int32 lDefault)
{
    SRow Row = BeginRow(pszLabel, pszHelp, SettingRowHeight(), SettingFontSize(), true);
    char szValue[32];
    if (*plValue == 0 && pszZero)
        SDL_strlcpy(szValue, pszZero, sizeof(szValue));
    else
        SDL_snprintf(szValue, sizeof(szValue), pszFormat, *plValue);
    const float fRange = static_cast<float>(lMax - lMin);
    const float fDefault = lDefault >= lMin ? static_cast<float>(lDefault - lMin) / fRange : -1.0f;
    float fDragFrac = -1.0f;
    const int32 lDelta = RowValue(Row, szValue, static_cast<float>(*plValue - lMin) / fRange, true, fDefault, false, &fDragFrac);
    if (fDragFrac >= 0.0f) {
        const float fRaw = static_cast<float>(lMin) + fDragFrac * fRange;
        const int32 lSteps = static_cast<int32>(SDL_floorf((fRaw - static_cast<float>(lMin)) / static_cast<float>(lStep) + 0.5f));
        const int32 lNew = SDL_clamp(lMin + lSteps * lStep, lMin, lMax);
        if (lNew != *plValue) {
            *plValue = lNew;
            return true;
        }
        return false;
    }
    if (!lDelta)
        return false;
    int32 lValue = *plValue + lDelta * lStep;
    // Enter wraps from the top back to the bottom, as a list would.
    if (lValue > lMax)
        lValue = lDelta > 0 && !s_Input.bRight && !Row.bClicked ? lMin : lMax;
    *plValue = SDL_clamp(lValue, lMin, lMax);
    return true;
}

bool FloatRow(const char *pszLabel, const char *pszHelp, float *pfValue, float fMin, float fMax, float fStep, const char *pszFormat,
    float fDefault)
{
    SRow Row = BeginRow(pszLabel, pszHelp, SettingRowHeight(), SettingFontSize(), true);
    char szValue[32];
    SDL_snprintf(szValue, sizeof(szValue), pszFormat, static_cast<double>(*pfValue));
    const float fMark = fDefault >= fMin ? (fDefault - fMin) / (fMax - fMin) : -1.0f;
    float fDragFrac = -1.0f;
    const int32 lDelta = RowValue(Row, szValue, (*pfValue - fMin) / (fMax - fMin), true, fMark, false, &fDragFrac);
    if (fDragFrac >= 0.0f) {
        const float fRaw = fMin + fDragFrac * (fMax - fMin);
        const float fSnapped = fMin + SDL_floorf((fRaw - fMin) / fStep + 0.5f) * fStep;
        const float fNew = SDL_clamp(fSnapped, fMin, fMax);
        if (SDL_fabsf(fNew - *pfValue) > 0.0001f) {
            *pfValue = fNew;
            return true;
        }
        return false;
    }
    if (!lDelta)
        return false;
    float fValue = *pfValue + static_cast<float>(lDelta) * fStep;
    if (fValue > fMax + fStep * 0.5f && !s_Input.bRight)
        fValue = fMin;
    *pfValue = SDL_clamp(fValue, fMin, fMax);
    return true;
}

// A row with a text field in the value column (a mod's string setting). A
// click on the field, or Enter on the row, starts typing; Enter or a click
// elsewhere ends it. Returns true when the edit ends with the text changed,
// with the new text in pszEdited.
bool TextRow(const char *pszLabel, const char *pszHelp, const char *pszValue, int32 lMaxBytes, char *pszEdited,
    size_t lEditedSize, bool bEnabled)
{
    // Only one field is edited at a time; it keeps its text here meanwhile.
    static char s_szEdit[SETTINGS_PATH_MAX];
    static ImGuiID s_EditId = 0;
    static ImGuiID s_FocusId = 0;
    const ImVec2 Start = ImGui::GetCursorScreenPos();
    const float fHeight = SettingRowHeight();
    const float fFieldWidth = MenuSize(250.0f, 272.0f);
    const float fRight = Start.x + s_Page.fRowWidth - Scaled(42.0f);
    ImGui::PushID(s_Page.lCount);
    const ImGuiID Id = ImGui::GetID("##text");
    char szShown[SETTINGS_PATH_MAX];
    char *pszBuffer = szShown;
    if (Id == s_EditId) {
        pszBuffer = s_szEdit;
    } else {
        SDL_strlcpy(szShown, pszValue, sizeof(szShown));
    }
    if (s_FocusId == Id) {
        ImGui::SetKeyboardFocusHere();
        s_FocusId = 0;
    }
    // The field comes before the row's button so that it, not the row, takes
    // the mouse.
    if (s_Page.bPhoneMenu)
        ImGui::PushFont(BodyFont(), Scaled(26.0f));
    ImGui::SetCursorScreenPos(ImVec2(fRight - fFieldWidth, Start.y + (fHeight - ImGui::GetFrameHeight()) * 0.5f));
    ImGui::SetNextItemWidth(fFieldWidth);
    ImGui::BeginDisabled(!bEnabled);
    const size_t lBufferSize = SDL_min(static_cast<size_t>(lMaxBytes) + 1, sizeof(szShown));
    ImGui::InputText("##text", pszBuffer, lBufferSize);
    ImGui::EndDisabled();
    if (s_Page.bPhoneMenu)
        ImGui::PopFont();
    if (ImGui::IsItemActivated() && Id != s_EditId) {
        SDL_strlcpy(s_szEdit, pszBuffer, sizeof(s_szEdit));
        s_EditId = Id;
    }
    bool bChanged = false;
    if (ImGui::IsItemDeactivated() && Id == s_EditId) {
        bChanged = ImGui::IsItemDeactivatedAfterEdit() && SDL_strcmp(s_szEdit, pszValue) != 0;
        if (bChanged)
            SDL_strlcpy(pszEdited, s_szEdit, lEditedSize);
        s_EditId = 0;
    }
    const bool bActive = ImGui::IsItemActive();
    ImGui::PopID();
    ImGui::SetCursorScreenPos(Start);
    SRow Row = BeginRow(pszLabel, pszHelp, fHeight, SettingFontSize(), bEnabled);
    if (Row.bFocused && !bActive && s_Input.bAccept)
        s_FocusId = Id;
    return bChanged;
}

// A row that does something (a file dialog, a reset).
bool ActionRow(const char *pszLabel, const char *pszHelp, const char *pszValue, bool bEnabled)
{
    SRow Row = BeginRow(pszLabel, pszHelp, SettingRowHeight(), SettingFontSize(), bEnabled, 0, pszValue != 0);
    if (pszValue) {
        RowValue(Row, pszValue, -1.0f, false);
    } else {
        const float fCentreY = (Row.Min.y + Row.Max.y) * 0.5f;
        ChevronRight(ImGui::GetWindowDrawList(), ValueRight(Row) - Scaled(4.0f), fCentreY, Scaled(6.5f), Row.bFocused ? COLOR_ON_RED : COLOR_MUTED, 1.7f);
    }
    return Row.bEnabled && (Row.bClicked || (Row.bFocused && s_Input.bAccept));
}

// Read-only rows can use the space between the label and the value column
// for longer values such as the list of items packed for a contract.
void InfoRow(const char *pszLabel, const char *pszValue)
{
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const ImVec2 Min = ImGui::GetCursorScreenPos();
    const float fLabelWrap = RowLabelWrap(true);
    const ImVec2 LabelSize = BoldFont()->CalcTextSizeA(SettingFontSize(), FLT_MAX, fLabelWrap, pszLabel);
    const float fValFont = MenuSize(17.5f, 28.0f);
    const float fRight = Min.x + s_Page.fRowWidth - Scaled(22.0f);
    const float fValueWrap = s_Page.bPhoneMenu ? s_Page.fRowWidth - LabelSize.x - Scaled(58.0f) : 0.0f;
    const ImVec2 ValueSize = BoldFont()->CalcTextSizeA(fValFont, FLT_MAX, fValueWrap, pszValue);
    float fValueX = fRight - ValueHalfSpan() - ValueSize.x * 0.5f;
    float fHeight = SettingRowHeight();
    if (s_Page.bPhoneMenu) {
        fValueX = pszLabel[0] ? SDL_min(fValueX, fRight - ValueSize.x) : Min.x + (s_Page.fRowWidth - ValueSize.x) * 0.5f;
        fHeight = SDL_max(fHeight, SDL_max(LabelSize.y, ValueSize.y) + Scaled(18.0f));
    }
    ImGui::Dummy(ImVec2(s_Page.fRowWidth, fHeight));
    pDraw->AddLine(ImVec2(Min.x, Min.y + fHeight), ImVec2(Min.x + s_Page.fRowWidth, Min.y + fHeight), COLOR_RULE, 1.0f);
    pDraw->AddText(BoldFont(), SettingFontSize(), ImVec2(Min.x + Scaled(18.0f), Min.y + (fHeight - LabelSize.y) * 0.5f), COLOR_MUTED, pszLabel, 0, fLabelWrap);
    pDraw->AddText(BoldFont(), fValFont, ImVec2(fValueX, Min.y + (fHeight - ValueSize.y) * 0.5f), COLOR_MUTED, pszValue, 0, fValueWrap);
}

// Prominent tracked uppercase section heading above right-column groups
// (Mods, Contracts, Settings), with generous breathing room above it.
void GroupLabel(const char *pszLabel)
{
    ImGui::Dummy(ImVec2(0.0f, s_Page.lCount == 0 ? Scaled(8.0f) : Scaled(34.0f)));
    const ImVec2 Position = ImGui::GetCursorScreenPos();
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fSize = MenuSize(17.5f, 28.0f);
    const ImVec2 LabelPos(Position.x + Scaled(18.0f), Position.y);
    const float fWrap = s_Page.fRowWidth - Scaled(36.0f);
    float fHeight = fSize;
    if (s_Page.bPhoneMenu && TrackedTextWidth(fSize, pszLabel, Scaled(2.2f), WEIGHT_HEAVY) > fWrap) {
        pDraw->AddText(HeavyFont(), fSize, LabelPos, COLOR_TEXT, pszLabel, 0, fWrap);
        fHeight = HeavyFont()->CalcTextSizeA(fSize, FLT_MAX, fWrap, pszLabel).y;
    } else {
        TrackedTextAt(pDraw, fSize, LabelPos, COLOR_TEXT, pszLabel, Scaled(2.2f), WEIGHT_HEAVY);
    }
    const float fRuleY = Position.y + fHeight + Scaled(10.0f);
    pDraw->AddLine(ImVec2(Position.x, fRuleY), ImVec2(Position.x + s_Page.fRowWidth, fRuleY), WithAlpha(COLOR_TEXT, 64), 1.5f);
    ImGui::Dummy(ImVec2(0.0f, fHeight + Scaled(12.0f)));
}

// White Room subpage top bar: clickable bordered "< BACK" box + wide-tracked page title.
void DrawSubpageHeader(const ImVec2 &Origin, float fMargin, const char *pszTitle)
{
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fY = Origin.y + Scaled(52.0f);
    const float fBoxW = Scaled(118.0f);
    const float fBoxH = Scaled(44.0f);
    const ImVec2 Min(Origin.x + fMargin, fY);
    const ImVec2 Max(Min.x + fBoxW, Min.y + fBoxH);
    ImGui::SetCursorScreenPos(Min);
    ImGui::PushID("back_btn");
    ImGui::InvisibleButton("##back", ImVec2(fBoxW, fBoxH));
    const bool bHover = ImGui::IsItemHovered();
    bool bClick = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    ImGui::PopID();
    // With the focus on BACK, Enter presses it and Down goes back to the page;
    // the page below sees no input this frame.
    if (nav.bBackFocused) {
        if (s_Input.bAccept) {
            nav.bBackFocused = false;
            bClick = true;
        } else if (s_Input.bDown) {
            nav.bBackFocused = false;
            s_Page.bScrollToFocus = true;
        }
        s_Input.bUp = false;
        s_Input.bDown = false;
        s_Input.bLeft = false;
        s_Input.bRight = false;
        s_Input.bAccept = false;
    }
    if (nav.bBackFocused)
        SetFocusTarget(Min, Max);
    const float fCover = FocusItemCoverage(Min, Max, nav.bBackFocused);
    if (bHover && !nav.bBackFocused)
        pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
    pDraw->AddRect(Min, Max, LerpColor(COLOR_TEXT, COLOR_RED, fCover), 0.0f, 0, Scaled(1.6f));
    const ImU32 lInk = LerpColor(COLOR_TEXT, COLOR_ON_RED, fCover);
    const float fCentreY = (Min.y + Max.y) * 0.5f;
    const float fBackSize = MenuSize(15.0f, 22.0f);
    const float fBackTrack = Scaled(2.2f);
    const float fBackW = TrackedTextWidth(fBackSize, "BACK", fBackTrack);
    const float fChevronGap = Scaled(12.0f);
    const float fTotal = Scaled(10.0f) + fChevronGap + fBackW;
    const float fStartX = Min.x + (fBoxW - fTotal) * 0.5f;
    ChevronLeft(pDraw, fStartX + Scaled(5.0f), fCentreY, Scaled(5.5f), lInk, 1.7f);
    TrackedTextAt(pDraw, fBackSize, ImVec2(fStartX + Scaled(10.0f) + fChevronGap, fCentreY - fBackSize * 0.52f), lInk, "BACK", fBackTrack, WEIGHT_BOLD);
    if (bClick)
        Back();
    const float fTitleSize = MenuSize(18.0f, 24.0f);
    TrackedTextAt(pDraw, fTitleSize, ImVec2(Max.x + Scaled(24.0f), fCentreY - fTitleSize * 0.52f), COLOR_TEXT, pszTitle, Scaled(3.6f), WEIGHT_BOLD);
}

const char *Upper(const char *pszText)
{
    static char s_aszBuffers[4][96];
    static int32 s_lNext;
    char *pszOut = s_aszBuffers[s_lNext];
    s_lNext = (s_lNext + 1) % 4;
    size_t i = 0;
    for (; pszText[i] && i + 1 < sizeof(s_aszBuffers[0]); i++)
        pszOut[i] = static_cast<char>(SDL_toupper(static_cast<unsigned char>(pszText[i])));
    pszOut[i] = 0;
    return pszOut;
}

// The scrolling part of a page: a child the width of the column with a thin
// red scrollbar and faded edges where more rows are hidden.
void BeginScrollList(const char *pszId, float fHeight)
{
    ImGui::BeginChild(pszId, ImVec2(s_Page.fRowWidth + Scaled(14.0f), fHeight), ImGuiChildFlags_None,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    s_Page.bInScroll = true;
    s_Page.ScrollMin = ImGui::GetWindowPos();
    const ImVec2 Size = ImGui::GetWindowSize();
    s_Page.ScrollMax = ImVec2(s_Page.ScrollMin.x + Size.x, s_Page.ScrollMin.y + Size.y);
    if (ImGui::GetScrollMaxY() > 0.0f) {
        SListTouch &touch = s_Page.touch;
        touch.bounds = { s_Page.ScrollMin.x, s_Page.ScrollMin.y, Size.x, Size.y };
        touch.threshold = SDL_max(4.0f, Scaled(12.0f));
        if (touch.gesture == SListTouch::Scroll) {
            s_Page.bScrollToFocus = false;
            ImGui::SetScrollY(SDL_clamp(ImGui::GetScrollY() + touch.scroll, 0.0f, ImGui::GetScrollMaxY()));
        }
    }
}

void EndScrollList()
{
    s_Page.bInScroll = false;
    const float fScroll = ImGui::GetScrollY();
    const float fMax = ImGui::GetScrollMaxY();
    const ImVec2 Min = ImGui::GetWindowPos();
    const ImVec2 Size = ImGui::GetWindowSize();
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    pDraw->PushClipRect(Min, ImVec2(Min.x + Size.x, Min.y + Size.y), false);
    const float fFade = Scaled(20.0f);
    const ImVec2 Max(Min.x + Size.x, Min.y + Size.y);
    const ImU32 lSolid = WithAlpha(COLOR_BG, 245);
    const ImU32 lClear = WithAlpha(COLOR_BG, 0);
    const bool bMore = fScroll < fMax - 1.0f;
    if (bMore)
        pDraw->AddRectFilledMultiColor(ImVec2(Min.x, Max.y - fFade), Max, lClear, lClear, lSolid, lSolid);
    if (fScroll > 1.0f)
        pDraw->AddRectFilledMultiColor(Min, ImVec2(Max.x, Min.y + fFade), lSolid, lSolid, lClear, lClear);
    if (fMax > 0.0f) {
        const float x = Max.x - Scaled(3.0f);
        pDraw->AddRectFilled(ImVec2(x - Scaled(1.0f), Min.y), ImVec2(x + Scaled(1.0f), Max.y), WithAlpha(COLOR_TEXT, 24));
        const float fThumb = SDL_max(Size.y * Size.y / (Size.y + fMax), Scaled(30.0f));
        const float fTop = Min.y + (Size.y - fThumb) * (fScroll / fMax);
        pDraw->AddRectFilled(ImVec2(x - Scaled(2.0f), fTop), ImVec2(x + Scaled(2.0f), fTop + fThumb), WithAlpha(COLOR_TEXT, 95));
    }
    pDraw->PopClipRect();
    ImGui::EndChild();
    if (bMore) {
        const float cx = Min.x + Size.x * 0.5f;
        const float cy = Max.y + Scaled(8.0f);
        ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(cx - Scaled(6.0f), cy - Scaled(3.0f)), ImVec2(cx + Scaled(6.0f), cy - Scaled(3.0f)),
            ImVec2(cx, cy + Scaled(3.5f)), COLOR_MUTED);
    }
}

// Left sidebar text block for Mods/Contracts fallback info.
float DrawHelpCard(const ImVec2 &Min, float fWidth, const char *pszTitle, const char *pszHelp)
{
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    float y = Min.y;
    const float fTitle = Scaled(32.0f);
    const float fWrap = s_Page.bPhoneMenu ? fWidth : 0.0f;
    pDraw->AddText(HeavyFont(), fTitle, ImVec2(Min.x, y), COLOR_TEXT, pszTitle, 0, fWrap);
    y += HeavyFont()->CalcTextSizeA(fTitle, FLT_MAX, fWrap, pszTitle).y + Scaled(18.0f);
    pDraw->AddLine(ImVec2(Min.x, y), ImVec2(Min.x + fWidth, y), COLOR_RULE, 1.0f);
    y += Scaled(18.0f);
    const float fBody = MenuSize(17.0f, 24.0f);
    pDraw->AddText(BodyFont(), fBody, ImVec2(Min.x, y), COLOR_BODY, pszHelp, 0, fWidth);
    return y - Min.y + BodyFont()->CalcTextSizeA(fBody, FLT_MAX, fWidth, pszHelp).y;
}

} // namespace LauncherUI
