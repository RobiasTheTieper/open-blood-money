#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "hitman3/hitman3/_sdl/launcherartsdl.h"
#include "hitman3/hitman3/_sdl/launchermodelsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/userfiles.h"
#include "hitman3/levelcontrol/levellinking.h"

namespace LauncherUI {

// ---------------------------------------------------------------------------
// Quick Play: its own screen rather than settings rows. A strip of mission
// cards with the chosen one large (each with its loading screen's picture,
// launcherartsdl.h), the difficulty, the loadout as cards that each open a
// picker, and Start. Every control is an item with a rectangle: the arrows
// move between items by where they are, and Left and Right change the
// mission, the difficulty, the gamemode and the loadout slot in place.

struct SQuickNav {
    int32 lCount;
    int32 alId[QUICK_MAX_NAV];
    ImVec2 aMin[QUICK_MAX_NAV];
    ImVec2 aMax[QUICK_MAX_NAV];
};

static SQuickNav s_QuickNav;
static SQuickNav s_PanelNav;

static const ImU32 COLOR_RED_CLEAR = IM_COL32(206, 12, 36, 0);

// Quick Play draws in layers: backgrounds, the red cursor (the launcher's
// focus block, easing from item to item), then text and pictures; the pickers
// have their box and the same three again over the screen.
enum {
    QUICK_LAYER_BACK = 0,
    QUICK_LAYER_CURSOR = 1,
    QUICK_LAYER_FRONT = 2,
    QUICK_LAYER_PANEL_BOX = 3,
    QUICK_LAYER_PANEL = 4,
    QUICK_LAYERS = 7
};

// 0 while the screen draws, QUICK_LAYER_PANEL while a picker does.
static int32 s_lQuickLayerBase;

static void QuickBack(ImDrawList *pDraw)
{
    pDraw->ChannelsSetCurrent(s_lQuickLayerBase + QUICK_LAYER_BACK);
}

static void QuickFront(ImDrawList *pDraw)
{
    pDraw->ChannelsSetCurrent(s_lQuickLayerBase + QUICK_LAYER_FRONT);
}

// How much of an item the red cursor covers (0 to 1): its type turns white
// as the cursor passes behind it.
static float QuickCover(const ImVec2 &Min, const ImVec2 &Max, bool bFocused)
{
    return FocusItemCoverage(Min, Max, bFocused);
}

static void NavAdd(SQuickNav *pNav, int32 lId, const ImVec2 &Min, const ImVec2 &Max)
{
    if (pNav->lCount == QUICK_MAX_NAV)
        return;
    pNav->alId[pNav->lCount] = lId;
    pNav->aMin[pNav->lCount] = Min;
    pNav->aMax[pNav->lCount] = Max;
    pNav->lCount++;
}

static bool NavHas(const SQuickNav &Nav, int32 lId)
{
    for (int32 i = 0; i != Nav.lCount; i++) {
        if (Nav.alId[i] == lId)
            return true;
    }
    return false;
}

// The next item past lFrom's edge in the direction (dx, dy): of the nearest
// row (or column) that way, the one closest across, by the gap between them
// and then by their centres.
static int32 NavStep(const SQuickNav &Nav, int32 lFrom, int32 dx, int32 dy)
{
    int32 lIndex = -1;
    for (int32 i = 0; i != Nav.lCount; i++) {
        if (Nav.alId[i] == lFrom)
            lIndex = i;
    }
    if (lIndex < 0)
        return Nav.lCount ? Nav.alId[0] : lFrom;
    const ImVec2 &A0 = Nav.aMin[lIndex];
    const ImVec2 &A1 = Nav.aMax[lIndex];
    const float fSlack = 1.0f;
    float afAlong[QUICK_MAX_NAV];
    float fNearest = FLT_MAX;
    for (int32 j = 0; j != Nav.lCount; j++) {
        const ImVec2 &B0 = Nav.aMin[j];
        const ImVec2 &B1 = Nav.aMax[j];
        afAlong[j] = -1.0f;
        if (j == lIndex)
            continue;
        if (dx > 0 && B0.x >= A1.x - fSlack)
            afAlong[j] = B0.x - A1.x;
        else if (dx < 0 && B1.x <= A0.x + fSlack)
            afAlong[j] = A0.x - B1.x;
        else if (dy > 0 && B0.y >= A1.y - fSlack)
            afAlong[j] = B0.y - A1.y;
        else if (dy < 0 && B1.y <= A0.y + fSlack)
            afAlong[j] = A0.y - B1.y;
        if (afAlong[j] >= 0.0f)
            afAlong[j] = SDL_max(afAlong[j], 0.0f);
    }
    // Left and Right keep to the row when anything in it lies that way.
    bool bSameRow = false;
    for (int32 j = 0; dx && j != Nav.lCount; j++)
        bSameRow = bSameRow || (afAlong[j] >= 0.0f && Nav.aMin[j].y < A1.y - fSlack && Nav.aMax[j].y > A0.y + fSlack);
    for (int32 j = 0; j != Nav.lCount; j++) {
        if (bSameRow && afAlong[j] >= 0.0f && !(Nav.aMin[j].y < A1.y - fSlack && Nav.aMax[j].y > A0.y + fSlack))
            afAlong[j] = -1.0f;
        if (afAlong[j] >= 0.0f)
            fNearest = SDL_min(fNearest, afAlong[j]);
    }
    int32 lBest = -1;
    float fBest = FLT_MAX;
    const float fRow = Scaled(12.0f);
    for (int32 j = 0; j != Nav.lCount; j++) {
        if (afAlong[j] < 0.0f || afAlong[j] > fNearest + fRow)
            continue;
        const ImVec2 &B0 = Nav.aMin[j];
        const ImVec2 &B1 = Nav.aMax[j];
        const float fAcross = dx ? SDL_max(0.0f, SDL_max(B0.y - A1.y, A0.y - B1.y)) : SDL_max(0.0f, SDL_max(B0.x - A1.x, A0.x - B1.x));
        const float fCentre = dx ? SDL_fabsf((B0.y + B1.y) - (A0.y + A1.y)) * 0.5f : SDL_fabsf((B0.x + B1.x) - (A0.x + A1.x)) * 0.5f;
        const float fScore = fAcross * 4.0f + fCentre;
        if (fScore < fBest) {
            fBest = fScore;
            lBest = j;
        }
    }
    return lBest >= 0 ? Nav.alId[lBest] : lFrom;
}
static float EaseTo(float fValue, float fTarget, float fRate)
{
    if (s_Launcher.pszCapturePath)
        return fTarget;
    const float fDt = SDL_clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    fValue += (fTarget - fValue) * (1.0f - SDL_expf(-fRate * fDt));
    return SDL_fabsf(fTarget - fValue) < 0.002f ? fTarget : fValue;
}

static bool QuickHovered(const ImVec2 &Min, const ImVec2 &Max, bool bLive)
{
    return bLive && ImGui::IsMouseHoveringRect(Min, Max);
}

static bool QuickClicked(bool bHovered)
{
    return bHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

// Makes the hovered item the focused one when the mouse moves or clicks.
static void QuickTrackHover(int32 lItem, bool bHovered)
{
    if (bHovered && (s_Input.bMouseMoved || ImGui::IsMouseClicked(ImGuiMouseButton_Left)))
        nav.lQuickFocus = lItem;
}

static const char *Ellipsize(ImFont *pFont, float fSize, const char *pszText, float fMaxW)
{
    static char s_szOut[160];
    if (pFont->CalcTextSizeA(fSize, FLT_MAX, 0.0f, pszText).x <= fMaxW)
        return pszText;
    size_t lLen = SDL_min(SDL_strlen(pszText), sizeof(s_szOut) - 4);
    for (; lLen; lLen--) {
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
static const char *EllipsizeLines(ImFont *pFont, float fSize, const char *pszText, float fMaxW, int32 lLines)
{
    static char s_szOut[256];
    const float fLineH = pFont->CalcTextSizeA(fSize, FLT_MAX, 0.0f, "Ag").y;
    const float fLimit = fLineH * static_cast<float>(lLines) + fLineH * 0.5f;
    if (pFont->CalcTextSizeA(fSize, FLT_MAX, fMaxW, pszText).y <= fLimit)
        return pszText;
    size_t lLen = SDL_min(SDL_strlen(pszText), sizeof(s_szOut) - 4);
    for (; lLen; lLen--) {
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

static ImTextureID ArtTexture(const SLauncherImage &Image)
{
    return static_cast<ImTextureID>(reinterpret_cast<intptr_t>(Image.pTexture));
}

// Fills the box with the picture, cropped to the box's shape about the
// height fFocusV (0 the top, 1 the bottom).
void DrawCover(ImDrawList *pDraw, const SLauncherImage &Image, const ImVec2 &Min, const ImVec2 &Max, float fFocusV, ImU32 lTint)
{
    const float fBox = (Max.x - Min.x) / SDL_max(Max.y - Min.y, 1.0f);
    const float fImage = static_cast<float>(Image.lWidth) / static_cast<float>(SDL_max(Image.lHeight, 1u));
    ImVec2 Uv0(0.0f, 0.0f), Uv1(1.0f, 1.0f);
    if (fBox > fImage) {
        const float fSpan = fImage / fBox;
        Uv0.y = SDL_clamp(fFocusV - fSpan * 0.5f, 0.0f, 1.0f - fSpan);
        Uv1.y = Uv0.y + fSpan;
    } else {
        const float fSpan = fBox / fImage;
        Uv0.x = 0.5f - fSpan * 0.5f;
        Uv1.x = 0.5f + fSpan * 0.5f;
    }
    pDraw->AddImage(ArtTexture(Image), Min, Max, Uv0, Uv1, lTint);
}

// A weapon's picture (LauncherModelWeaponPicture) with the upgrades in
// lUpgrades, turning with bTurning, in a box about Centre: as long as its
// length on the weapons' shared scale makes it, the longest the box's width,
// and smaller only where it would be wider or taller than the box. False
// while it is not ready.
// With bRight, Centre.x is the right edge of the box instead.
bool DrawWeaponPicture(ImDrawList *pDraw, const char *pszModel, uint64 lUpgrades, bool bTurning, const ImVec2 &Centre, float fMaxW, float fMaxH,
    ImU32 lTint, bool bRight)
{
    float fAspect = 0.0f;
    float fLength = 1.0f;
    SDL_GPUTexture *pPicture = pszModel ? LauncherModelWeaponPicture(pszModel, lUpgrades, bTurning, &fAspect, &fLength) : 0;
    if (!pPicture || fAspect <= 0.0f)
        return false;
    const float w = SDL_min(SDL_min(fMaxW * fLength, fMaxW), fMaxH * fAspect);
    const float h = w / fAspect;
    const float x = bRight ? Centre.x - w : Centre.x - w * 0.5f;
    pDraw->AddImage(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(pPicture)), ImVec2(x, Centre.y - h * 0.5f), ImVec2(x + w, Centre.y + h * 0.5f),
        ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), lTint);
    return true;
}
static const char *WeaponKindName(int32 lKind)
{
    static const char *const s_apszKinds[] = { "Pistol", "Submachine gun", "Assault rifle", "Shotgun", "Rifle" };
    return lKind >= 0 && lKind < static_cast<int32>(IM_ARRAYSIZE(s_apszKinds)) ? s_apszKinds[lKind] : "";
}

// One past the last mission: the campaign's, then the active mods' levels.
static int32 QuickMissionEnd()
{
    return SDL_min(static_cast<int32>(IM_ARRAYSIZE(s_MissionNames)) + ModManagerLevelCount(), static_cast<int32>(QUICK_MAX_MISSIONS));
}

static void SetQuickMission(int32 lMission)
{
    lMission = SDL_clamp(lMission, static_cast<int32>(LEVEL_M01), QuickMissionEnd() - 1);
    if (lMission == s_iMission)
        return;
    s_iMission = lMission;
    Settings().lLastMission = lMission;
    SettingsSave();
}

static void SetQuickNotoriety(int32 lNotoriety)
{
    lNotoriety = SDL_clamp(lNotoriety, 0, 100) / 10 * 10;
    if (lNotoriety == s_iNotoriety)
        return;
    s_iNotoriety = lNotoriety;
    Settings().lLastNotoriety = lNotoriety;
    SettingsSave();
}

// What a notoriety does to the people 47 meets (Alllevels_Perceptionconverter's
// recognition roll, ZClothTracker's and ZHM3ActorProperties' disguise checks).
static const char *NotorietyEffect(int32 lNotoriety)
{
    if (lNotoriety < 10)
        return "Nobody recognises 47.";
    if (lNotoriety < 30)
        return "Now and then someone who sees 47 up close takes an interest in him.";
    if (lNotoriety < 50)
        return "People take an interest in 47 more often, and see through his disguises faster.";
    if (lNotoriety < 60)
        return "Recognising 47 can make people suspicious, and they see through his disguises faster.";
    if (lNotoriety < 70)
        return "Recognising 47 can make people suspicious, and they look him over from further away.";
    if (lNotoriety < 90)
        return "Recognising 47 can make people raise the alarm. Disguises fail faster, and from further away.";
    return "Infamous: people who recognise 47 often raise the alarm, and look him over from half as far again.";
}

static void SetQuickDifficulty(int32 lDifficulty)
{
    lDifficulty = SDL_clamp(lDifficulty, 0, static_cast<int32>(IM_ARRAYSIZE(s_Difficulties)) - 1);
    if (lDifficulty == s_iDifficulty)
        return;
    s_iDifficulty = lDifficulty;
    Settings().lLastDifficulty = lDifficulty;
    SettingsSave();
}

// The saved loadouts (LOADOUT_SLOTS): each change is kept in the chosen slot,
// and choosing another slot swaps the whole loadout.
static void SetLoadoutSlot(int32 lSlot)
{
    SSettingsSDL &S = Settings();
    lSlot = (lSlot + LOADOUT_SLOTS) % LOADOUT_SLOTS;
    if (lSlot == S.lLoadoutSlot)
        return;
    LoadoutToText(S.aszLoadouts[S.lLoadoutSlot], LOADOUT_TEXT_MAX);
    S.lLoadoutSlot = lSlot;
    LoadoutFromText(S.aszLoadouts[lSlot]);
    SettingsSave();
}

static void LoadoutChanged()
{
    SSettingsSDL &S = Settings();
    LoadoutToText(S.aszLoadouts[S.lLoadoutSlot], LOADOUT_TEXT_MAX);
    SettingsSave();
}

static int CountUpgrades(int lWeapon)
{
    int lCount = 0;
    for (int i = 0; i != LoadoutUpgradeCount(lWeapon); i++)
        lCount += LoadoutUpgradeOn(lWeapon, i) ? 1 : 0;
    return lCount;
}

static int CountEquipment()
{
    int lCount = 0;
    for (int i = 0; i != LoadoutEquipmentCount(); i++)
        lCount += LoadoutEquipmentOn(i) ? 1 : 0;
    return lCount;
}

// The pictures for the PC data being played, by campaign slot.
void EnsureQuickArt()
{
    static const char *s_apszFolders[LAUNCHER_ART_MISSIONS];
    const int32 lCount = SDL_min(static_cast<int32>(IM_ARRAYSIZE(s_MissionNames)), static_cast<int32>(LAUNCHER_ART_MISSIONS));
    for (int32 i = 0; i != lCount; i++)
        s_apszFolders[i] = ZLevelLinking::s_asLevelname[i][NAME];
    LauncherArtEnsureLoaded(CanPlay() ? LauncherGameSource() : 0, s_apszFolders, lCount, s_Launcher.pszCapturePath != 0);
    LauncherModelEnsureLoaded(CanPlay() ? LauncherGameSource() : 0, s_Launcher.pszCapturePath != 0);
}

// One mission's card: its picture (dark until it loads, and for mod levels),
// its number and its title. fChosen lifts the shade from the chosen mission
// and draws its red bar; fFocus draws the red frame.
static void DrawMissionTile(ImDrawList *pDraw, int32 lMission, const ImVec2 &Min, const ImVec2 &Max, float fChosen, float fFocus, bool bHovered)
{
    const float fW = Max.x - Min.x;
    const float fH = Max.y - Min.y;
    pDraw->AddRectFilled(Min, Max, IM_COL32(24, 23, 25, 255));
    const SModLevelDef *pCustom = CustomMissionAt(lMission);
    SLauncherImage Image;
    if (!pCustom && LauncherArtMission(lMission, &Image))
        DrawCover(pDraw, Image, Min, Max, 0.42f, IM_COL32_WHITE);
    const int iDim = static_cast<int>((1.0f - fChosen) * (bHovered ? 40.0f : 110.0f));
    if (iDim > 0)
        pDraw->AddRectFilled(Min, Max, IM_COL32(14, 14, 16, iDim));
    pDraw->AddRectFilledMultiColor(ImVec2(Min.x, Max.y - fH * 0.55f), Max, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 215),
        IM_COL32(0, 0, 0, 215));
    const float fPad = Scaled(16.0f);
    char szNumber[16];
    if (pCustom)
        SDL_strlcpy(szNumber, "MOD", sizeof(szNumber));
    else
        SDL_snprintf(szNumber, sizeof(szNumber), "%02d", static_cast<int>(lMission));
    const float fNumberSize = Scaled(14.0f);
    pDraw->PushClipRect(Min, Max, true);
    TrackedTextAt(pDraw, fNumberSize, ImVec2(Min.x + fPad, Min.y + fPad - Scaled(2.0f)), IM_COL32(255, 255, 255, 225), szNumber, Scaled(2.4f),
        WEIGHT_BOLD);
    const char *pszTitle = Upper(pCustom ? pCustom->szTitle : s_MissionNames[lMission]);
    const float fTitleSize = Scaled(24.0f);
    const float fWrap = fW - fPad * 2.0f;
    const ImVec2 TitleSize = HeavyFont()->CalcTextSizeA(fTitleSize, FLT_MAX, fWrap, pszTitle);
    if (pCustom && pCustom->szBriefing[0]) {
        const ImVec2 Start(Min.x + fPad, Min.y + fPad + Scaled(24.0f));
        const ImVec2 End(Max.x - fPad, Max.y - fPad - TitleSize.y - Scaled(10.0f));
        if (End.y > Start.y) {
            pDraw->PushClipRect(Start, End, true);
            pDraw->AddText(BodyFont(), Scaled(15.0f), Start, COLOR_BODY, pCustom->szBriefing, 0, fWrap);
            pDraw->PopClipRect();
        }
    }
    const float fBar = Scaled(5.0f) * fChosen;
    pDraw->AddText(HeavyFont(), fTitleSize, ImVec2(Min.x + fPad, Max.y - fPad - fBar - TitleSize.y), COLOR_ON_RED, pszTitle, 0, fWrap);
    if (fBar > 0.0f)
        pDraw->AddRectFilled(ImVec2(Min.x, Max.y - fBar), Max, COLOR_RED);
    pDraw->PopClipRect();
    if (fFocus > 0.0f) {
        const float fInset = Scaled(1.5f);
        pDraw->AddRect(ImVec2(Min.x - fInset, Min.y - fInset), ImVec2(Max.x + fInset, Max.y + fInset), LerpColor(COLOR_RED_CLEAR, COLOR_RED, fFocus),
            0.0f, 0, Scaled(4.0f));
    }
}

// The missions side by side, all one size, the chosen one bright and kept in
// view; the strip eases from one to the next. A click chooses a card; the
// wheel steps.
static void DrawMissionStrip(ImDrawList *pDraw, float fLeft, float fRight, float fTop, float fHeight, bool bLive)
{
    const int32 lFirst = LEVEL_M01;
    const int32 lEnd = QuickMissionEnd();
    const float fCardW = fHeight * 16.0f / 9.0f;
    const float fGap = Scaled(14.0f);
    if (nav.fCarousel < 0.0f)
        nav.fCarousel = static_cast<float>(s_iMission);
    // Let the strip follow the finger, then snap to a mission on release.
    // Only the final choice is saved, just as for a tap on a card.
    SListTouch &touch = s_Page.touch;
    if (bLive) {
        touch.bounds = { fLeft, fTop, fRight - fLeft, fHeight };
        touch.threshold = SDL_max(4.0f, Scaled(12.0f));
    }
    if (bLive && touch.gesture == SListTouch::Horizontal) {
        const float pitch = fCardW + fGap;
        const float margin = SDL_clamp((fRight - fLeft - fCardW) / (2.0f * pitch), 0.0f, (lEnd - 1 - lFirst) * 0.5f);
        const float start = SDL_clamp(static_cast<float>(s_iMission), lFirst + margin, lEnd - 1 - margin);
        const float delta = (touch.start.x - touch.last.x) / pitch;
        nav.fCarousel = SDL_clamp(start + delta, static_cast<float>(lFirst), static_cast<float>(lEnd - 1));
        if (touch.released && SDL_fabsf(delta) >= 0.25f) {
            const int32 mission = static_cast<int32>(SDL_roundf(nav.fCarousel));
            SetQuickMission(delta > 0 ? SDL_max(s_iMission + 1, mission) : SDL_min(s_iMission - 1, mission));
            nav.lQuickFocus = QUICK_MISSION;
        }
    } else {
        nav.fCarousel = EaseTo(nav.fCarousel, static_cast<float>(s_iMission), 13.0f);
    }
    float afCentre[QUICK_MAX_MISSIONS];
    float afW[QUICK_MAX_MISSIONS];
    float afChosen[QUICK_MAX_MISSIONS];
    for (int32 i = lFirst; i < lEnd; i++) {
        afChosen[i] = SDL_clamp(1.0f - SDL_fabsf(static_cast<float>(i) - nav.fCarousel), 0.0f, 1.0f);
        afW[i] = fCardW;
        afCentre[i] = i == lFirst ? afW[i] * 0.5f : afCentre[i - 1] + afW[i - 1] * 0.5f + fGap + afW[i] * 0.5f;
    }
    const float fPos = SDL_clamp(nav.fCarousel, static_cast<float>(lFirst), static_cast<float>(lEnd - 1));
    const int32 lFloor = static_cast<int32>(SDL_floorf(fPos));
    const int32 lNext = SDL_min(lFloor + 1, lEnd - 1);
    const float fAt = afCentre[lFloor] + (afCentre[lNext] - afCentre[lFloor]) * (fPos - static_cast<float>(lFloor));
    // The chosen card in the middle, but the strip never leaves a gap at
    // either end when it is wider than the screen.
    const float fTotal = afCentre[lEnd - 1] + afW[lEnd - 1] * 0.5f;
    float fShift = (fLeft + fRight) * 0.5f - fAt;
    if (fTotal <= fRight - fLeft)
        fShift = (fLeft + fRight - fTotal) * 0.5f;
    else
        fShift = SDL_clamp(fShift, fRight - fTotal, fLeft);
    const ImVec2 ClipMin(fLeft, fTop - Scaled(6.0f));
    const ImVec2 ClipMax(fRight, fTop + fHeight + Scaled(6.0f));
    pDraw->PushClipRect(ClipMin, ClipMax, true);
    int32 lClicked = -1;
    for (int32 i = lFirst; i < lEnd; i++) {
        const float x = afCentre[i] + fShift;
        const float h = afW[i] * 9.0f / 16.0f;
        const ImVec2 Min(SDL_roundf(x - afW[i] * 0.5f), SDL_roundf(fTop + (fHeight - h) * 0.5f));
        const ImVec2 Max(SDL_roundf(x + afW[i] * 0.5f), SDL_roundf(fTop + (fHeight + h) * 0.5f));
        if (Max.x < ClipMin.x || Min.x > ClipMax.x)
            continue;
        const bool bHovered = QuickHovered(ImVec2(SDL_max(Min.x, fLeft), Min.y), ImVec2(SDL_min(Max.x, fRight), Max.y), bLive);
        if (QuickClicked(bHovered))
            lClicked = i;
        if (bHovered && i == s_iMission)
            QuickTrackHover(QUICK_MISSION, true);
        DrawMissionTile(pDraw, i, Min, Max, afChosen[i], 0.0f, bHovered);
        if (i == s_iMission)
            NavAdd(&s_QuickNav, QUICK_MISSION, Min, Max);
    }
    pDraw->PopClipRect();
    // Faded ends where more cards are hidden.
    const float fFade = Scaled(56.0f);
    if (afCentre[lFirst] - afW[lFirst] * 0.5f + fShift < fLeft - 1.0f)
        pDraw->AddRectFilledMultiColor(ImVec2(fLeft - 1.0f, ClipMin.y), ImVec2(fLeft + fFade, ClipMax.y), COLOR_BG, WithAlpha(COLOR_BG, 0),
            WithAlpha(COLOR_BG, 0), COLOR_BG);
    if (fTotal + fShift > fRight + 1.0f)
        pDraw->AddRectFilledMultiColor(ImVec2(fRight - fFade, ClipMin.y), ImVec2(fRight + 1.0f, ClipMax.y), WithAlpha(COLOR_BG, 0), COLOR_BG, COLOR_BG,
            WithAlpha(COLOR_BG, 0));
    if (lClicked >= 0) {
        SetQuickMission(lClicked);
        nav.lQuickFocus = QUICK_MISSION;
    }
    if (bLive && ImGui::IsMouseHoveringRect(ClipMin, ClipMax)) {
        nav.fCarouselWheel += ImGui::GetIO().MouseWheel + ImGui::GetIO().MouseWheelH;
        while (SDL_fabsf(nav.fCarouselWheel) >= 1.0f) {
            const int32 lStep = nav.fCarouselWheel > 0.0f ? -1 : 1;
            nav.fCarouselWheel += static_cast<float>(lStep);
            SetQuickMission(s_iMission + lStep);
            nav.lQuickFocus = QUICK_MISSION;
        }
    } else {
        nav.fCarouselWheel = 0.0f;
    }
}

// The controls row's labels sit above their controls instead of beside them
// when the row is too narrow for them beside (4:3, small windows).
static bool s_bQuickLabelsAbove;

// The room a control's label takes beside it.
static float ControlLabelWidth(const char *pszLabel)
{
    return pszLabel && !s_bQuickLabelsAbove ? TrackedTextWidth(Scaled(13.0f), pszLabel, Scaled(2.2f)) + Scaled(18.0f) : 0.0f;
}

// A control's label, beside it at x (returning where the control starts) or
// above it.
static float DrawControlLabel(ImDrawList *pDraw, const char *pszLabel, float x, float y, float fHeight)
{
    if (!pszLabel)
        return x;
    const float fLabelSize = Scaled(13.0f);
    if (s_bQuickLabelsAbove) {
        TrackedTextAt(pDraw, fLabelSize, ImVec2(x, y - fLabelSize - Scaled(9.0f)), COLOR_MUTED, pszLabel, Scaled(2.2f), WEIGHT_BOLD);
        return x;
    }
    TrackedTextAt(pDraw, fLabelSize, ImVec2(x, y + fHeight * 0.5f - fLabelSize * 0.55f), COLOR_MUTED, pszLabel, Scaled(2.2f), WEIGHT_BOLD);
    return x + ControlLabelWidth(pszLabel);
}

// The width DrawSegments takes.
static float SegmentsWidth(const char *pszLabel, const char *const *apszNames, int32 lCount)
{
    float w = ControlLabelWidth(pszLabel);
    for (int32 i = 0; i != lCount; i++)
        w += TrackedTextWidth(Scaled(15.0f), apszNames[i], Scaled(2.0f)) + Scaled(36.0f);
    return w;
}

// The choices of the difficulty and the loadout slot are items of their own:
// the arrows move between them, and only Enter (A) or a click chooses.
enum {
    QUICK_SEGMENTS = 100,
    QUICK_SEGMENT_MAX = 20
};

static int32 SegmentBase(int32 lItem)
{
    return QUICK_SEGMENTS + (lItem == QUICK_SLOT ? QUICK_SEGMENT_MAX : 0);
}

// The choice of lItem's control the focus is on, or -1.
static int32 FocusedSegment(int32 lItem)
{
    const int32 lIndex = nav.lQuickFocus - SegmentBase(lItem);
    return lIndex >= 0 && lIndex < QUICK_SEGMENT_MAX ? lIndex : -1;
}

// A label, then choices side by side: the chosen one filled black, the
// focused one red. A click chooses. Returns the right edge.
static float DrawSegments(ImDrawList *pDraw, int32 lItem, const char *pszLabel, const char *const *apszNames, int32 lCount, int32 *plValue,
    const ImVec2 &Pos, float fHeight, bool bLive)
{
    const float fCentreY = Pos.y + fHeight * 0.5f;
    float x = DrawControlLabel(pDraw, pszLabel, Pos.x, Pos.y, fHeight);
    const float fTextSize = Scaled(15.0f);
    const float fTrack = Scaled(2.0f);
    const ImVec2 GroupMin(x, Pos.y);
    const int32 lBase = SegmentBase(lItem);
    for (int32 i = 0; i != lCount && i != QUICK_SEGMENT_MAX; i++) {
        const int32 lId = lBase + i;
        const float w = TrackedTextWidth(fTextSize, apszNames[i], fTrack) + Scaled(36.0f);
        const ImVec2 Min(x, Pos.y);
        const ImVec2 Max(x + w, Pos.y + fHeight);
        const float fCover = QuickCover(Min, Max, bLive && nav.lQuickFocus == lId);
        const bool bHovered = QuickHovered(Min, Max, bLive);
        QuickTrackHover(lId, bHovered);
        if (QuickClicked(bHovered))
            *plValue = i;
        NavAdd(&s_QuickNav, lId, Min, Max);
        const bool bChosen = i == *plValue;
        QuickBack(pDraw);
        if (bChosen)
            pDraw->AddRectFilled(Min, Max, COLOR_TEXT);
        else if (bHovered)
            pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
        if (i && !bChosen && i - 1 != *plValue)
            pDraw->AddLine(ImVec2(x, Pos.y + Scaled(10.0f)), ImVec2(x, Max.y - Scaled(10.0f)), COLOR_TRACK, 1.0f);
        QuickFront(pDraw);
        TrackedTextAt(pDraw, fTextSize, ImVec2(x + Scaled(18.0f), fCentreY - fTextSize * 0.55f),
            bChosen ? LerpColor(COLOR_ON_INK, COLOR_ON_RED, fCover) : LerpColor(COLOR_TEXT, COLOR_ON_RED, fCover), apszNames[i], fTrack, WEIGHT_BOLD);
        x += w;
    }
    pDraw->AddRect(GroupMin, ImVec2(x, Pos.y + fHeight), COLOR_TEXT, 0.0f, 0, Scaled(1.6f));
    return x;
}
// A label and a value between arrows (the gamemode). *plStep is -1 or 1 when
// an arrow was clicked. Returns the right edge.
static float DrawCycler(ImDrawList *pDraw, int32 lItem, const char *pszLabel, const char *pszValue, const ImVec2 &Pos, float fHeight, float fWidth,
    bool bLive, int32 *plStep)
{
    const float fCentreY = Pos.y + fHeight * 0.5f;
    const ImVec2 Min(DrawControlLabel(pDraw, pszLabel, Pos.x, Pos.y, fHeight), Pos.y);
    const ImVec2 Max(Min.x + fWidth, Pos.y + fHeight);
    const float fCover = QuickCover(Min, Max, bLive && nav.lQuickFocus == lItem);
    const bool bHovered = QuickHovered(Min, Max, bLive);
    if (bHovered) {
        QuickBack(pDraw);
        pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
        QuickFront(pDraw);
    }
    pDraw->AddRect(Min, Max, LerpColor(COLOR_TEXT, COLOR_RED, fCover), 0.0f, 0, Scaled(1.6f));
    const ImU32 lInk = LerpColor(COLOR_TEXT, COLOR_ON_RED, fCover);
    const float fArrow = Scaled(34.0f);
    ChevronLeft(pDraw, Min.x + fArrow * 0.5f, fCentreY, Scaled(5.5f), lInk, 1.7f);
    ChevronRight(pDraw, Max.x - fArrow * 0.5f, fCentreY, Scaled(5.5f), lInk, 1.7f);
    const float fTextSize = Scaled(15.0f);
    const char *pszShown = Ellipsize(BoldFont(), fTextSize, pszValue, fWidth - fArrow * 2.0f);
    const float fTextW = TextSize(BoldFont(), fTextSize, pszShown).x;
    StyledTextAt(pDraw, fTextSize, ImVec2((Min.x + Max.x - fTextW) * 0.5f, fCentreY - fTextSize * 0.58f), lInk, pszShown, WEIGHT_BOLD);
    *plStep = 0;
    if (QuickClicked(bHovered))
        *plStep = ImGui::GetIO().MousePos.x < (Min.x + Max.x) * 0.5f ? -1 : 1;
    QuickTrackHover(lItem, bHovered);
    NavAdd(&s_QuickNav, lItem, Min, Max);
    return Max.x;
}

// The width of the notoriety's box.
static float NotorietyBoxWidth()
{
    return Scaled(96.0f);
}

// The notoriety: its label, then a box with the value and a chevron that opens
// its picker. Grey on Rookie, which has none. Returns true when clicked.
static bool DrawNotoriety(ImDrawList *pDraw, const ImVec2 &Pos, float fHeight, bool bLive, float *pfRight)
{
    const ImVec2 Min(DrawControlLabel(pDraw, "NOTORIETY", Pos.x, Pos.y, fHeight), Pos.y);
    const ImVec2 Max(Min.x + NotorietyBoxWidth(), Pos.y + fHeight);
    const float fCover = QuickCover(Min, Max, bLive && nav.lQuickFocus == QUICK_NOTORIETY);
    const bool bHovered = QuickHovered(Min, Max, bLive);
    QuickTrackHover(QUICK_NOTORIETY, bHovered);
    NavAdd(&s_QuickNav, QUICK_NOTORIETY, Min, Max);
    if (bHovered) {
        QuickBack(pDraw);
        pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
        QuickFront(pDraw);
    }
    pDraw->AddRect(Min, Max, LerpColor(COLOR_TEXT, COLOR_RED, fCover), 0.0f, 0, Scaled(1.6f));
    const ImU32 lInk = LerpColor(s_iDifficulty > 0 ? COLOR_TEXT : COLOR_DISABLED, COLOR_ON_RED, fCover);
    const float fCentreY = (Min.y + Max.y) * 0.5f;
    char szValue[8];
    SDL_snprintf(szValue, sizeof(szValue), "%d", s_iNotoriety);
    const float fTextSize = Scaled(15.0f);
    TrackedTextAt(pDraw, fTextSize, ImVec2(Min.x + Scaled(18.0f), fCentreY - fTextSize * 0.55f), lInk, szValue, Scaled(2.0f), WEIGHT_BOLD);
    ChevronRight(pDraw, Max.x - Scaled(18.0f), fCentreY, Scaled(4.5f), LerpColor(COLOR_TEXT, COLOR_ON_RED, fCover), 1.6f);
    *pfRight = Max.x;
    return QuickClicked(bHovered);
}

// One loadout card: what it is, its weapon's picture (faint, bGhost, while
// the slot is empty) or a large figure, the choice's name and a detail. Red
// while focused.
static void DrawLoadoutCard(ImDrawList *pDraw, const ImVec2 &Min, const ImVec2 &Max, float fCover, bool bHovered, bool bEnabled, const char *pszEyebrow,
    const char *pszModel, uint64 lUpgrades, bool bTurning, bool bGhost, const char *pszFigure, const char *pszName, const char *pszDetail)
{
    const ImU32 lInk = bEnabled ? LerpColor(COLOR_TEXT, COLOR_ON_RED, fCover) : COLOR_DISABLED;
    const ImU32 lMuted = bEnabled ? LerpColor(COLOR_MUTED, IM_COL32(255, 255, 255, 215), fCover) : COLOR_DISABLED;
    if (bHovered && bEnabled) {
        QuickBack(pDraw);
        pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
        QuickFront(pDraw);
    }
    pDraw->AddRect(Min, Max, bEnabled ? LerpColor(COLOR_TEXT, COLOR_RED, fCover) : COLOR_TRACK, 0.0f, 0, Scaled(1.6f));
    const float fPad = Scaled(16.0f);
    // A wide card keeps its text on the left and its icon or figure on the
    // right; a tall one puts the icon between them.
    const bool bWide = Max.x - Min.x > (Max.y - Min.y) * 2.2f;
    float fInnerW = bWide ? (Max.x - Min.x) * 0.48f - fPad : Max.x - Min.x - fPad * 2.0f;
    // Beside a figure, or with neither picture nor figure, the text may run
    // further across.
    if (bWide && !pszModel)
        fInnerW = Max.x - Min.x - fPad * 2.0f - (pszFigure ? TextSize(HeavyFont(), Scaled(52.0f), pszFigure).x + Scaled(64.0f) : Scaled(24.0f));
    const float fEyebrow = Scaled(12.5f);
    TrackedTextAt(pDraw, fEyebrow, ImVec2(Min.x + fPad, Min.y + fPad - Scaled(2.0f)), lMuted, pszEyebrow, Scaled(2.2f), WEIGHT_BOLD);
    if (bEnabled)
        ChevronRight(pDraw, Max.x - fPad - Scaled(2.0f), Min.y + fPad + Scaled(5.0f), Scaled(4.5f), lMuted, 1.6f);
    float yBottom = Max.y - fPad + Scaled(2.0f);
    if (pszDetail && pszDetail[0]) {
        const float fDetail = Scaled(14.5f);
        const char *pszShown = EllipsizeLines(BodyFont(), fDetail, pszDetail, fInnerW, 2);
        const float h = BodyFont()->CalcTextSizeA(fDetail, FLT_MAX, fInnerW, pszShown).y;
        pDraw->AddText(BodyFont(), fDetail, ImVec2(Min.x + fPad, yBottom - h), lMuted, pszShown, 0, fInnerW);
        yBottom -= h + Scaled(3.0f);
    }
    const float fName = Scaled(19.0f);
    const char *pszName2 = Ellipsize(BoldFont(), fName, pszName, fInnerW);
    const float fNameH = TextSize(BoldFont(), fName, pszName2).y;
    StyledTextAt(pDraw, fName, ImVec2(Min.x + fPad, yBottom - fNameH), lInk, pszName2, WEIGHT_BOLD);
    // Where the icon or the figure goes.
    float fAreaLeft = Min.x + fPad;
    float fAreaRight = fAreaLeft + fInnerW;
    float fAreaTop = Min.y + fPad + fEyebrow + Scaled(8.0f);
    float fAreaBottom = yBottom - fNameH - Scaled(8.0f);
    if (bWide) {
        fAreaLeft = Min.x + (Max.x - Min.x) * 0.5f;
        fAreaRight = Max.x - fPad - Scaled(26.0f);
        fAreaTop = Min.y + fPad;
        fAreaBottom = Max.y - fPad;
    }
    if (fAreaBottom - fAreaTop < Scaled(16.0f))
        return;
    // A wide card's picture or figure keeps to its right.
    const ImVec2 Centre(bWide ? fAreaRight : (fAreaLeft + fAreaRight) * 0.5f, (fAreaTop + fAreaBottom) * 0.5f);
    const ImU32 lTint = bGhost ? IM_COL32(255, 255, 255, 64) : IM_COL32_WHITE;
    if (DrawWeaponPicture(pDraw, pszModel, lUpgrades, bTurning && !bGhost, Centre, (fAreaRight - fAreaLeft) * 0.9f, fAreaBottom - fAreaTop, lTint, bWide))
        return;
    if (pszFigure) {
        const float fSize = SDL_min(fAreaBottom - fAreaTop, Scaled(52.0f));
        const ImVec2 Size = TextSize(HeavyFont(), fSize, pszFigure);
        const float x = bWide ? fAreaRight - Size.x : fAreaLeft;
        StyledTextAt(pDraw, fSize, ImVec2(x, Centre.y - Size.y * 0.5f), lInk, pszFigure, WEIGHT_HEAVY);
    }
}

// ---------------------------------------------------------------------------
// The loadout pickers, over the screen.

struct SPanelItem {
    bool bFocused;
    bool bHovered;
    bool bActivated;
    float fCover;
};

// An item of the open picker, numbered in the order drawn. bPreferred takes
// the focus when the picker opens (the chosen option).
static SPanelItem PanelItem(const ImVec2 &Min, const ImVec2 &Max, bool bEnabled, bool bPreferred)
{
    SPanelItem Item = { false, false, false, 0.0f };
    const int32 lId = nav.lPanelItems++;
    if (lId >= QUICK_MAX_NAV)
        return Item;
    if (bEnabled)
        NavAdd(&s_PanelNav, lId, Min, Max);
    if (bEnabled && bPreferred && nav.lPanelFocus < 0)
        nav.lPanelFocus = lId;
    Item.bHovered = bEnabled && ImGui::IsMouseHoveringRect(Min, Max);
    const bool bClicked = Item.bHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (Item.bHovered && (s_Input.bMouseMoved || bClicked))
        nav.lPanelFocus = lId;
    Item.bFocused = bEnabled && nav.lPanelFocus == lId;
    Item.bActivated = bClicked || (Item.bFocused && s_Input.bAccept);
    Item.fCover = QuickCover(Min, Max, Item.bFocused);
    return Item;
}

// A large choice (a weapon): its picture and name. The chosen one sits on a
// darker ground with a heavier frame and a tick, so the weapon's own colours
// stay readable; the focused one is red.
static bool PanelOption(ImDrawList *pDraw, const ImVec2 &Min, const ImVec2 &Max, const char *pszName, const char *pszModel, uint64 lUpgrades,
    bool bChosen)
{
    const SPanelItem Item = PanelItem(Min, Max, true, bChosen);
    const float c = Item.fCover;
    QuickBack(pDraw);
    if (bChosen)
        pDraw->AddRectFilled(Min, Max, s_pPalette->lPictureGround);
    else if (Item.bHovered)
        pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
    QuickFront(pDraw);
    pDraw->AddRect(Min, Max, LerpColor(bChosen ? COLOR_TEXT : COLOR_TRACK, COLOR_RED, c), 0.0f, 0, Scaled(bChosen ? 3.0f : 1.4f));
    const ImU32 lInk = LerpColor(COLOR_TEXT, COLOR_ON_RED, c);
    if (bChosen) {
        // The tick, top right.
        const float s = Scaled(22.0f);
        const ImVec2 TMin(Max.x - s, Min.y);
        pDraw->AddRectFilled(TMin, ImVec2(Max.x, Min.y + s), LerpColor(COLOR_TEXT, COLOR_ON_RED, c));
        const ImU32 lTick = LerpColor(COLOR_ON_INK, COLOR_RED, c);
        const float t = Scaled(2.0f);
        pDraw->AddLine(ImVec2(TMin.x + s * 0.24f, Min.y + s * 0.52f), ImVec2(TMin.x + s * 0.43f, Min.y + s * 0.70f), lTick, t);
        pDraw->AddLine(ImVec2(TMin.x + s * 0.43f, Min.y + s * 0.70f), ImVec2(TMin.x + s * 0.76f, Min.y + s * 0.32f), lTick, t);
    }
    const float fPad = Scaled(12.0f);
    float fName = Scaled(15.0f);
    const float fNameRoom = Max.x - Min.x - fPad * 2.0f;
    // Widths round to whole pixels, so step down until it fits.
    while (fName > Scaled(10.0f) && TextSize(BoldFont(), fName, Upper(pszName)).x > fNameRoom)
        fName -= Scaled(0.5f);
    const char *pszShown = Ellipsize(BoldFont(), fName, Upper(pszName), fNameRoom);
    const ImVec2 NameSize = TextSize(BoldFont(), fName, pszShown);
    const bool bPicture = pszModel != 0;
    const float fNameY = bPicture ? Max.y - fPad - NameSize.y : (Min.y + Max.y - NameSize.y) * 0.5f;
    StyledTextAt(pDraw, fName, ImVec2((Min.x + Max.x - NameSize.x) * 0.5f, fNameY), lInk, pszShown, WEIGHT_BOLD);
    if (bPicture) {
        const float fTop = Min.y + fPad + Scaled(4.0f);
        const float fBottom = fNameY - Scaled(6.0f);
        DrawWeaponPicture(pDraw, pszModel, lUpgrades, Item.bFocused, ImVec2((Min.x + Max.x) * 0.5f, (fTop + fBottom) * 0.5f),
            (Max.x - Min.x) - fPad * 2.0f, fBottom - fTop, IM_COL32_WHITE);
    }
    return Item.bActivated;
}

// A switch (an upgrade, a piece of equipment): a box that is ticked when it
// is on, and its name. With bRadio, one of a set.
static bool PanelChip(ImDrawList *pDraw, const ImVec2 &Min, const ImVec2 &Max, const char *pszName, bool bOn, bool bEnabled, bool bRadio)
{
    const SPanelItem Item = PanelItem(Min, Max, bEnabled, bOn && bRadio);
    const float c = Item.fCover;
    QuickBack(pDraw);
    if (bOn && bEnabled)
        pDraw->AddRectFilled(Min, Max, COLOR_TEXT);
    else if (Item.bHovered)
        pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
    QuickFront(pDraw);
    pDraw->AddRect(Min, Max, !bEnabled ? COLOR_RULE : LerpColor(bOn ? COLOR_TEXT : COLOR_TRACK, COLOR_RED, c), 0.0f, 0, Scaled(1.4f));
    const ImU32 lInk = !bEnabled ? COLOR_DISABLED : (bOn ? LerpColor(COLOR_ON_INK, COLOR_ON_RED, c) : LerpColor(COLOR_TEXT, COLOR_ON_RED, c));
    const float fCentreY = (Min.y + Max.y) * 0.5f;
    const float fBox = Scaled(16.0f);
    const ImVec2 BoxMin(Min.x + Scaled(14.0f), fCentreY - fBox * 0.5f);
    const ImVec2 BoxMax(BoxMin.x + fBox, BoxMin.y + fBox);
    if (bRadio) {
        const ImVec2 Centre((BoxMin.x + BoxMax.x) * 0.5f, fCentreY);
        pDraw->AddCircle(Centre, fBox * 0.5f, lInk, 20, Scaled(1.5f));
        if (bOn)
            pDraw->AddCircleFilled(Centre, fBox * 0.24f, lInk, 16);
    } else {
        pDraw->AddRect(BoxMin, BoxMax, lInk, 0.0f, 0, Scaled(1.5f));
        if (bOn) {
            const float t = Scaled(2.0f);
            pDraw->AddLine(ImVec2(BoxMin.x + fBox * 0.22f, fCentreY + fBox * 0.02f), ImVec2(BoxMin.x + fBox * 0.42f, BoxMax.y - fBox * 0.24f), lInk, t);
            pDraw->AddLine(ImVec2(BoxMin.x + fBox * 0.42f, BoxMax.y - fBox * 0.24f), ImVec2(BoxMax.x - fBox * 0.18f, BoxMin.y + fBox * 0.24f), lInk, t);
        }
    }
    const float fRight = Max.x - Scaled(12.0f);
    const float fText = Scaled(15.5f);
    const float fTextX = BoxMax.x + Scaled(12.0f);
    const char *pszShown = Ellipsize(BoldFont(), fText, pszName, fRight - fTextX);
    StyledTextAt(pDraw, fText, ImVec2(fTextX, fCentreY - TextSize(BoldFont(), fText, pszShown).y * 0.5f), lInk, pszShown, WEIGHT_BOLD);
    return Item.bActivated;
}

// A filled bar with its label in the middle (DONE): black, red while focused.
static bool PanelBar(ImDrawList *pDraw, const ImVec2 &Min, const ImVec2 &Max, const char *pszLabel)
{
    const SPanelItem Item = PanelItem(Min, Max, true, false);
    QuickBack(pDraw);
    pDraw->AddRectFilled(Min, Max, COLOR_TEXT);
    QuickFront(pDraw);
    const float fSize = Scaled(17.0f);
    const float fTrack = Scaled(3.0f);
    const float w = TrackedTextWidth(fSize, pszLabel, fTrack);
    TrackedTextAt(pDraw, fSize, ImVec2((Min.x + Max.x - w) * 0.5f, (Min.y + Max.y) * 0.5f - fSize * 0.55f), LerpColor(COLOR_ON_INK, COLOR_ON_RED, Item.fCover), pszLabel, fTrack, WEIGHT_BOLD);
    return Item.bActivated;
}

// A small text button (ALL, NONE).
static bool PanelButton(ImDrawList *pDraw, const ImVec2 &Min, const ImVec2 &Max, const char *pszLabel, bool bEnabled)
{
    const SPanelItem Item = PanelItem(Min, Max, bEnabled, false);
    const float c = Item.fCover;
    if (Item.bHovered) {
        QuickBack(pDraw);
        pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
        QuickFront(pDraw);
    }
    pDraw->AddRect(Min, Max, !bEnabled ? COLOR_RULE : LerpColor(COLOR_TEXT, COLOR_RED, c), 0.0f, 0, Scaled(1.4f));
    const float fSize = Scaled(13.5f);
    const float fTrack = Scaled(2.0f);
    const float w = TrackedTextWidth(fSize, pszLabel, fTrack);
    TrackedTextAt(pDraw, fSize, ImVec2((Min.x + Max.x - w) * 0.5f, (Min.y + Max.y) * 0.5f - fSize * 0.55f),
        !bEnabled ? COLOR_DISABLED : LerpColor(COLOR_TEXT, COLOR_ON_RED, c), pszLabel, fTrack, WEIGHT_BOLD);
    return Item.bActivated;
}

// A section's name with ALL and NONE on the right when bActions. Returns 1
// for ALL, -1 for NONE, else 0; *pfY moves below it.
static int32 PanelSection(ImDrawList *pDraw, float fLeft, float fRight, float *pfY, const char *pszLabel, bool bActions, bool bEnabled)
{
    const float fH = Scaled(34.0f);
    const float fCentreY = *pfY + fH * 0.5f;
    const float fSize = Scaled(13.5f);
    TrackedTextAt(pDraw, fSize, ImVec2(fLeft, fCentreY - fSize * 0.55f), bEnabled ? COLOR_TEXT : COLOR_DISABLED, pszLabel, Scaled(2.4f), WEIGHT_BOLD);
    int32 lResult = 0;
    if (bActions) {
        const float w = Scaled(84.0f);
        if (PanelButton(pDraw, ImVec2(fRight - w * 2.0f - Scaled(8.0f), *pfY), ImVec2(fRight - w - Scaled(8.0f), *pfY + fH), "ALL", bEnabled))
            lResult = 1;
        if (PanelButton(pDraw, ImVec2(fRight - w, *pfY), ImVec2(fRight, *pfY + fH), "NONE", bEnabled))
            lResult = -1;
    }
    *pfY += fH + Scaled(12.0f);
    return lResult;
}

// Columns of chips as wide as fit with at least fMinW each.
struct SChipGrid {
    float fLeft;
    float fTop;
    float fW;
    float fH;
    float fGap;
    int32 lColumns;
};

static SChipGrid ChipGrid(float fLeft, float fRight, float fTop, float fMinW)
{
    SChipGrid Grid;
    Grid.fGap = Scaled(10.0f);
    Grid.lColumns = SDL_max(1, static_cast<int32>((fRight - fLeft + Grid.fGap) / (fMinW + Grid.fGap)));
    Grid.fW = (fRight - fLeft - Grid.fGap * static_cast<float>(Grid.lColumns - 1)) / static_cast<float>(Grid.lColumns);
    Grid.fH = Scaled(50.0f);
    Grid.fLeft = fLeft;
    Grid.fTop = fTop;
    return Grid;
}

static ImVec2 ChipMin(const SChipGrid &Grid, int32 i)
{
    return ImVec2(Grid.fLeft + static_cast<float>(i % Grid.lColumns) * (Grid.fW + Grid.fGap),
        Grid.fTop + static_cast<float>(i / Grid.lColumns) * (Grid.fH + Grid.fGap));
}

static float ChipGridBottom(const SChipGrid &Grid, int32 lCount)
{
    const int32 lRows = (lCount + Grid.lColumns - 1) / Grid.lColumns;
    return Grid.fTop + static_cast<float>(lRows) * (Grid.fH + Grid.fGap);
}

// A weapon's upgrades as switches. Returns true when one changed.
static bool PanelUpgrades(ImDrawList *pDraw, int32 lWeapon, float fLeft, float fRight, float *pfY, bool bEnabled)
{
    bool bChanged = false;
    const int32 lAll = PanelSection(pDraw, fLeft, fRight, pfY, "UPGRADES", true, bEnabled);
    if (lAll != 0) {
        LoadoutSetAllUpgrades(lWeapon, lAll > 0);
        bChanged = true;
    }
    const SChipGrid Grid = ChipGrid(fLeft, fRight, *pfY, Scaled(230.0f));
    const int32 lCount = LoadoutUpgradeCount(lWeapon);
    for (int32 i = 0; i != lCount; i++) {
        const ImVec2 Min = ChipMin(Grid, i);
        const bool bOn = LoadoutUpgradeOn(lWeapon, i);
        if (PanelChip(pDraw, Min, ImVec2(Min.x + Grid.fW, Min.y + Grid.fH), SentenceCase(LoadoutUpgradeName(lWeapon, i)), bOn, bEnabled, false)) {
            LoadoutSetUpgrade(lWeapon, i, !bOn);
            bChanged = true;
        }
    }
    *pfY = ChipGridBottom(Grid, lCount);
    return bChanged;
}

static const char *QuickPanelTitle(int32 lPanel)
{
    switch (lPanel) {
    case QUICK_PISTOL:
        return "PISTOL";
    case QUICK_SMG:
        return "SMG";
    case QUICK_LARGE:
        return "LARGE WEAPON";
    case QUICK_EQUIPMENT:
        return "EQUIPMENT";
    case QUICK_NOTORIETY:
        return "NOTORIETY";
    default:
        return "";
    }
}

static void DrawQuickPanel(ImDrawList *pDraw, const ImVec2 &Origin, const ImVec2 &Area, float fLeft, float fRight, float fTop, float fBottom)
{
    s_PanelNav.lCount = 0;
    nav.lPanelItems = 0;
    // The screen behind fades back; the picker is as tall as what it holds,
    // its box drawn behind it once that is known.
    pDraw->ChannelsSetCurrent(QUICK_LAYER_PANEL_BOX);
    pDraw->AddRectFilled(Origin, ImVec2(Origin.x + Area.x, Origin.y + Area.y), WithAlpha(COLOR_BG, 228));
    s_lQuickLayerBase = QUICK_LAYER_PANEL;
    QuickFront(pDraw);
    const float fW = SDL_min(fRight - fLeft, Scaled(1120.0f));
    const ImVec2 Min((fLeft + fRight - fW) * 0.5f, fTop);
    ImVec2 Max(Min.x + fW, fBottom);
    const float fPad = Scaled(34.0f);
    const float x0 = Min.x + fPad;
    const float x1 = Max.x - fPad;
    float y = Min.y + fPad - Scaled(6.0f);
    const char *pszTitle = QuickPanelTitle(nav.lQuickPanel);
    const float fTitle = Scaled(44.0f);
    StyledTextAt(pDraw, fTitle, ImVec2(x0 - Scaled(2.0f), y), COLOR_TEXT, pszTitle, WEIGHT_HEAVY);
    const float fTitleTop = y;
    const float fTitleH = TextSize(HeavyFont(), fTitle, pszTitle).y;
    y += fTitleH + Scaled(22.0f);
    bool bChanged = false;
    bool bClose = false;

    if (nav.lQuickPanel >= QUICK_PISTOL && nav.lQuickPanel <= QUICK_LARGE) {
        // The slot's weapons as a grid of pictures, up to seven to a row and
        // the rows as even as they go, then the chosen custom weapon's
        // upgrades.
        const int32 lSlot = nav.lQuickPanel - QUICK_PISTOL;
        int32 *plChosen = LoadoutGun(lSlot);
        const int32 lOptions = LoadoutGunOptionCount(lSlot);
        const float fGap = Scaled(10.0f);
        const float fRowW = x1 - x0;
        const int32 lMaxColumns = SDL_clamp(static_cast<int32>((fRowW + fGap) / (Scaled(128.0f) + fGap)), 2, 7);
        const int32 lRows = (lOptions + lMaxColumns - 1) / lMaxColumns;
        const int32 lColumns = (lOptions + lRows - 1) / lRows;
        const float fOptionW = (fRowW - fGap * static_cast<float>(lColumns - 1)) / static_cast<float>(lColumns);
        const float fOptionH = Scaled(84.0f);
        for (int32 i = 0; i != lOptions; i++) {
            const ImVec2 OMin(SDL_roundf(x0 + static_cast<float>(i % lColumns) * (fOptionW + fGap)),
                y + static_cast<float>(i / lColumns) * (fOptionH + fGap));
            const ImVec2 OMax(OMin.x + fOptionW, OMin.y + fOptionH);
            const char *pszName = i == 0 ? "None" : LoadoutGunOptionName(lSlot, i);
            if (PanelOption(pDraw, OMin, OMax, pszName, LoadoutGunOptionModel(lSlot, i), LoadoutGunOptionUpgrades(lSlot, i), *plChosen == i)) {
                *plChosen = i;
                bChanged = true;
            }
        }
        y += static_cast<float>(lRows) * (fOptionH + fGap) - fGap + Scaled(22.0f);
        const int32 lWeapon = LoadoutGunOptionWeapon(lSlot, *plChosen);
        if (lWeapon >= 0 && PanelUpgrades(pDraw, lWeapon, x0, x1, &y, true))
            bChanged = true;
    } else if (nav.lQuickPanel == QUICK_EQUIPMENT) {
        // ALL and NONE on the title's line.
        float yActions = fTitleTop + fTitleH * 0.5f - Scaled(17.0f);
        const int32 lAll = PanelSection(pDraw, x0, x1, &yActions, "", true, true);
        if (lAll != 0) {
            LoadoutSetAllEquipment(lAll > 0);
            bChanged = true;
        }
        const SChipGrid Grid = ChipGrid(x0, x1, y, Scaled(250.0f));
        for (int32 i = 0; i != LoadoutEquipmentCount(); i++) {
            const ImVec2 CMin = ChipMin(Grid, i);
            const bool bOn = LoadoutEquipmentOn(i);
            if (PanelChip(pDraw, CMin, ImVec2(CMin.x + Grid.fW, CMin.y + Grid.fH), SentenceCase(LoadoutEquipmentName(i)), bOn, true, false)) {
                LoadoutSetEquipment(i, !bOn);
                bChanged = true;
            }
        }
        y = ChipGridBottom(Grid, LoadoutEquipmentCount());
    } else if (nav.lQuickPanel == QUICK_NOTORIETY) {
        // The values in tens on one row (two when narrow), and what the
        // focused one does.
        const float fBody = Scaled(17.0f);
        const int32 lCount = 11;
        SChipGrid Grid = ChipGrid(x0, x1, y, Scaled(64.0f));
        if (Grid.lColumns < lCount)
            Grid = ChipGrid(x0, x1, y, (x1 - x0) / 6.0f - Grid.fGap);
        else
            Grid = ChipGrid(x0, x1, y, (x1 - x0 + Grid.fGap) / static_cast<float>(lCount) - Grid.fGap);
        Grid.fH = Scaled(60.0f);
        int32 lShown = s_iNotoriety;
        for (int32 i = 0; i != lCount; i++) {
            const ImVec2 CMin = ChipMin(Grid, i);
            char szValue[8];
            SDL_snprintf(szValue, sizeof(szValue), "%d", i * 10);
            if (nav.lPanelFocus == nav.lPanelItems)
                lShown = i * 10;
            if (PanelOption(pDraw, CMin, ImVec2(CMin.x + Grid.fW, CMin.y + Grid.fH), szValue, 0, 0, s_iNotoriety == i * 10))
                SetQuickNotoriety(i * 10);
        }
        y = ChipGridBottom(Grid, lCount) + Scaled(8.0f);
        const char *pszEffect = NotorietyEffect(lShown);
        const float fEffectH = BodyFont()->CalcTextSizeA(fBody, FLT_MAX, x1 - x0, pszEffect).y;
        pDraw->AddText(BodyFont(), fBody, ImVec2(x0, y), COLOR_TEXT, pszEffect, 0, x1 - x0);
        y += SDL_max(fEffectH, fBody * 2.4f);
    }

    // DONE, a bar across the bottom.
    y += Scaled(14.0f);
    const float fDoneH = Scaled(54.0f);
    if (PanelBar(pDraw, ImVec2(x0, y), ImVec2(x1, y + fDoneH), "DONE"))
        bClose = true;
    y += fDoneH;
    Max.y = SDL_min(fBottom, y + fPad);
    pDraw->ChannelsSetCurrent(QUICK_LAYER_PANEL_BOX);
    pDraw->AddRectFilled(Min, Max, COLOR_BG);
    pDraw->AddRect(Min, Max, COLOR_TEXT, 0.0f, 0, Scaled(1.6f));
    s_lQuickLayerBase = 0;

    if (bChanged)
        LoadoutChanged();
    if (nav.lPanelFocus < 0 || !NavHas(s_PanelNav, nav.lPanelFocus))
        nav.lPanelFocus = s_PanelNav.lCount ? s_PanelNav.alId[0] : -1;
    if (s_Input.bLeft)
        nav.lPanelFocus = NavStep(s_PanelNav, nav.lPanelFocus, -1, 0);
    else if (s_Input.bRight)
        nav.lPanelFocus = NavStep(s_PanelNav, nav.lPanelFocus, 1, 0);
    else if (s_Input.bUp)
        nav.lPanelFocus = NavStep(s_PanelNav, nav.lPanelFocus, 0, -1);
    else if (s_Input.bDown)
        nav.lPanelFocus = NavStep(s_PanelNav, nav.lPanelFocus, 0, 1);
    // A click outside the picker, Back or DONE closes it.
    const bool bOutside = ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseHoveringRect(Min, Max) &&
        ImGui::GetIO().MousePos.y < fBottom;
    if (bClose || bOutside || s_Input.bBack) {
        nav.lQuickPanel = -1;
        s_Input.bBack = false;
    }
}

static void OpenQuickPanel(int32 lPanel)
{
    nav.lQuickPanel = lPanel;
    nav.lPanelFocus = -1;
}

// Aims the cursor at the focused item where it was last drawn (for the
// mission, a frame around it).
static void QuickAimCursor()
{
    const bool bPanel = nav.lQuickPanel >= 0;
    const SQuickNav &Nav = bPanel ? s_PanelNav : s_QuickNav;
    const int32 lFocus = bPanel ? nav.lPanelFocus : nav.lQuickFocus;
    for (int32 i = 0; i != Nav.lCount; i++) {
        if (Nav.alId[i] != lFocus)
            continue;
        ImVec2 Min = Nav.aMin[i];
        ImVec2 Max = Nav.aMax[i];
        if (!bPanel && lFocus == QUICK_MISSION) {
            const float fFrame = Scaled(4.0f);
            Min = ImVec2(Min.x - fFrame, Min.y - fFrame);
            Max = ImVec2(Max.x + fFrame, Max.y + fFrame);
        }
        SetFocusTarget(Min, Max);
        return;
    }
}

// Draws the cursor in its layer (not behind the window, as the other pages
// have it) and puts the layers together.
static void QuickFinishLayers(ImDrawList *pDraw, bool bPanel)
{
    if (s_FocusAnim.bHasTarget) {
        pDraw->ChannelsSetCurrent((bPanel ? QUICK_LAYER_PANEL : 0) + QUICK_LAYER_CURSOR);
        pDraw->AddRectFilled(ImVec2(s_FocusAnim.fX, s_FocusAnim.fY), ImVec2(s_FocusAnim.fX + s_FocusAnim.fW, s_FocusAnim.fY + s_FocusAnim.fH), COLOR_RED);
        s_FocusAnim.bHasTarget = false;
    }
    s_lQuickLayerBase = 0;
    pDraw->ChannelsMerge();
}

void DrawQuickPlay(const ImVec2 &Origin, const ImVec2 &Area, float fMargin, float fBottom)
{
    EnsureQuickArt();
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    SSettingsSDL &S = Settings();
    if (s_Launcher.entering) {
        nav.lQuickPanel = -1;
        nav.fCarousel = -1.0f;
        if (nav.lQuickPanelOnEnter >= 0) {
            OpenQuickPanel(nav.lQuickPanelOnEnter);
            nav.lQuickPanelOnEnter = -1;
        }
    }
    const int32 lEnd = QuickMissionEnd();
    if (s_iMission >= lEnd)
        s_iMission = static_cast<int32>(IM_ARRAYSIZE(s_MissionNames)) - 1;
    S.lLastMission = s_iMission;
    S.lLastDifficulty = s_iDifficulty;
    const bool bLive = nav.lQuickPanel < 0;
    const bool bLoadout = HasLoadout();
    QuickAimCursor();
    pDraw->ChannelsSplit(QUICK_LAYERS);
    s_lQuickLayerBase = 0;
    QuickFront(pDraw);
    s_QuickNav.lCount = 0;
    s_Page.bFocusClears = false;
    // No help line under Quick Play.
    s_Page.pszHelp = 0;

    // The header: BACK, the cursor's stop above the missions, and the title.
    bool bGoBack = false;
    {
        const ImVec2 Min(Origin.x + fMargin, Origin.y + Scaled(52.0f));
        const ImVec2 Max(Min.x + Scaled(118.0f), Min.y + Scaled(44.0f));
        const bool bHovered = QuickHovered(Min, Max, bLive);
        QuickTrackHover(QUICK_BACK, bHovered);
        bGoBack = QuickClicked(bHovered);
        NavAdd(&s_QuickNav, QUICK_BACK, Min, Max);
        const float fCover = QuickCover(Min, Max, bLive && nav.lQuickFocus == QUICK_BACK);
        if (bHovered) {
            QuickBack(pDraw);
            pDraw->AddRectFilled(Min, Max, COLOR_HOVER);
            QuickFront(pDraw);
        }
        pDraw->AddRect(Min, Max, LerpColor(COLOR_TEXT, COLOR_RED, fCover), 0.0f, 0, Scaled(1.6f));
        const ImU32 lInk = LerpColor(COLOR_TEXT, COLOR_ON_RED, fCover);
        const float fCentreY = (Min.y + Max.y) * 0.5f;
        const float fBackSize = Scaled(15.0f);
        const float fBackTrack = Scaled(2.2f);
        const float fBackW = TrackedTextWidth(fBackSize, "BACK", fBackTrack);
        const float fStartX = Min.x + (Max.x - Min.x - (Scaled(22.0f) + fBackW)) * 0.5f;
        ChevronLeft(pDraw, fStartX + Scaled(5.0f), fCentreY, Scaled(5.5f), lInk, 1.7f);
        TrackedTextAt(pDraw, fBackSize, ImVec2(fStartX + Scaled(22.0f), fCentreY - fBackSize * 0.52f), lInk, "BACK", fBackTrack, WEIGHT_BOLD);
        const float fTitleSize = Scaled(18.0f);
        TrackedTextAt(pDraw, fTitleSize, ImVec2(Max.x + Scaled(24.0f), fCentreY - fTitleSize * 0.52f), COLOR_TEXT, "QUICK PLAY", Scaled(3.6f),
            WEIGHT_BOLD);
    }

    const float fLeft = Origin.x + fMargin;
    const float fRight = Origin.x + Area.x - fMargin;
    const float fTop = Origin.y + Scaled(124.0f);
    const float fControlsH = Scaled(44.0f);
    const float fCardH = Scaled(112.0f);
    const float fStartH = Scaled(62.0f);
    // The loadout's cards, two to a row: Pistol and SMG, then Large weapon and
    // Equipment, then the gamemode's when there is one.
    const int32 lModeMod = FindActiveGamemodeModIndex();
    const SModInfo *pModeMod = lModeMod >= 0 ? ModManagerGet(lModeMod) : 0;
    const bool bModeCard = pModeMod && HasCardSettings(pModeMod);
    const int32 lCards = 4 + (bModeCard ? 1 : 0);
    const int32 lRows = (lCards + 1) / 2;
    const float fGap = Scaled(14.0f);
    const float fCardsH = fCardH * static_cast<float>(lRows) + fGap * static_cast<float>(lRows - 1);
    static const char *const s_apszSlots[LOADOUT_SLOTS] = { "1", "2", "3", "4", "5" };
    const int32 lModes = SDL_min(ModManagerGamemodeChoiceCount(), static_cast<int32>(MOD_MAX_COUNT));
    const float fControlGap = Scaled(44.0f);
    float fModeW = Scaled(240.0f);
    s_bQuickLabelsAbove = false;
    for (int32 lTry = 0; lTry != 2; lTry++) {
        float fRow = SegmentsWidth("DIFFICULTY", s_Difficulties, IM_ARRAYSIZE(s_Difficulties)) + fControlGap + ControlLabelWidth("NOTORIETY") +
            NotorietyBoxWidth() + fControlGap + SegmentsWidth("LOADOUT SLOT", s_apszSlots, LOADOUT_SLOTS);
        if (lModes > 1)
            fRow += fControlGap + ControlLabelWidth("GAMEMODE") + fModeW;
        if (fRow <= fRight - fLeft)
            break;
        s_bQuickLabelsAbove = true;
        fModeW = Scaled(170.0f);
    }
    const float fLabelsAboveH = s_bQuickLabelsAbove ? Scaled(22.0f) : 0.0f;
    const float fStripH = SDL_clamp(fBottom - fTop - Scaled(22.0f) - fLabelsAboveH - fControlsH - Scaled(30.0f) - fCardsH - Scaled(16.0f) - fStartH,
        Scaled(120.0f), Scaled(220.0f));
    float y = fTop;
    DrawMissionStrip(pDraw, fLeft, fRight, y, fStripH, bLive);
    y += fStripH + Scaled(22.0f) + fLabelsAboveH;

    // The difficulty, the loadout's slot and the gamemode on one row, and where
    // the mission sits.
    float x = DrawSegments(pDraw, QUICK_DIFFICULTY, "DIFFICULTY", s_Difficulties, IM_ARRAYSIZE(s_Difficulties), &s_iDifficulty, ImVec2(fLeft, y),
        fControlsH, bLive);
    if (s_iDifficulty != S.lLastDifficulty) {
        S.lLastDifficulty = s_iDifficulty;
        SettingsSave();
    }
    bool bOpenNotoriety = DrawNotoriety(pDraw, ImVec2(x + fControlGap, y), fControlsH, bLive, &x);
    {
        // At the right of the row.
        int32 lSlot = S.lLoadoutSlot;
        const float fSlotW = SegmentsWidth("LOADOUT SLOT", s_apszSlots, LOADOUT_SLOTS);
        DrawSegments(pDraw, QUICK_SLOT, "LOADOUT SLOT", s_apszSlots, LOADOUT_SLOTS, &lSlot, ImVec2(SDL_max(fRight - fSlotW, x + Scaled(44.0f)), y),
            fControlsH, bLive);
        if (lSlot != S.lLoadoutSlot)
            SetLoadoutSlot(lSlot);
    }
    if (lModes > 1) {
        int32 lStep = 0;
        x = DrawCycler(pDraw, QUICK_GAMEMODE, "GAMEMODE", Upper(ModManagerGamemodeChoiceTitle(ModManagerActiveGamemodeChoice())),
            ImVec2(x + fControlGap, y), fControlsH, fModeW, bLive, &lStep);
        if (lStep) {
            ModManagerSetActiveGamemodeChoice((ModManagerActiveGamemodeChoice() + lStep + lModes) % lModes);
            nav.lQuickFocus = QUICK_GAMEMODE;
        }
    }
    y += fControlsH + Scaled(30.0f);

    const float fCardW = (fRight - fLeft - fGap) * 0.5f;
    int32 lOpen = -1;
    if (!bLoadout) {
        const ImVec2 Min(fLeft, y);
        const ImVec2 Max(fRight, y + fCardH * 2.0f + fGap);
        pDraw->AddRect(Min, Max, COLOR_TRACK, 0.0f, 0, Scaled(1.6f));
        const char *pszFixed = "This mission has a fixed loadout.";
        const float fSize = Scaled(18.0f);
        const ImVec2 Size = TextSize(BodyFont(), fSize, pszFixed);
        TextAt(pDraw, BodyFont(), fSize, ImVec2((Min.x + Max.x - Size.x) * 0.5f, (Min.y + Max.y - Size.y) * 0.5f), COLOR_MUTED, pszFixed);
    }
    for (int32 c = 0; c != lCards; c++) {
        const int32 lItem = c < 4 ? QUICK_PISTOL + c : QUICK_MODE;
        if (lItem != QUICK_MODE && !bLoadout)
            continue;
        const ImVec2 Min(fLeft + static_cast<float>(c % 2) * (fCardW + fGap), y + static_cast<float>(c / 2) * (fCardH + fGap));
        const ImVec2 Max(Min.x + fCardW, Min.y + fCardH);
        const bool bHovered = QuickHovered(Min, Max, bLive);
        QuickTrackHover(lItem, bHovered);
        if (QuickClicked(bHovered))
            lOpen = lItem;
        NavAdd(&s_QuickNav, lItem, Min, Max);
        char szDetail[256];
        szDetail[0] = 0;
        const float fCover = QuickCover(Min, Max, bLive && nav.lQuickFocus == lItem);
        // The focused card's weapon turns.
        const bool bTurning = bLive && nav.lQuickFocus == lItem;
        if (lItem <= QUICK_LARGE) {
            // A gun slot: its weapon, and the custom weapon's upgrades or what
            // kind of weapon it is. Empty, a faint example.
            static const char *const s_apszEyebrows[LOADOUT_GUN_SLOTS] = { "PISTOL", "SMG", "LARGE WEAPON" };
            const int32 lSlot = lItem - QUICK_PISTOL;
            const int32 lOption = *LoadoutGun(lSlot);
            const int32 lWeapon = LoadoutGunOptionWeapon(lSlot, lOption);
            const char *pszKind = lSlot == LOADOUT_GUN_LARGE ? WeaponKindName(LoadoutGunOptionKind(lSlot, lOption)) : 0;
            if (lWeapon >= 0) {
                const int lUp = CountUpgrades(lWeapon);
                SDL_snprintf(szDetail, sizeof(szDetail), "%s%s%d upgrade%s", pszKind ? pszKind : "", pszKind ? ", " : "", lUp, lUp == 1 ? "" : "s");
            } else if (lOption) {
                SDL_strlcpy(szDetail, pszKind ? pszKind : "Collected", sizeof(szDetail));
            }
            // The empty slot's example: the slot's first custom weapon.
            const int32 lPictured = lOption ? lOption : 1;
            DrawLoadoutCard(pDraw, Min, Max, fCover, bHovered, true, s_apszEyebrows[lSlot], LoadoutGunOptionModel(lSlot, lPictured),
                lOption ? LoadoutGunOptionUpgrades(lSlot, lOption) : 0, bTurning, !lOption, 0, lOption ? LoadoutGunOptionName(lSlot, lOption) : "None",
                szDetail);
        } else if (lItem == QUICK_EQUIPMENT) {
            char szItems[32];
            const int lItems = CountEquipment();
            if (lItems)
                SDL_snprintf(szItems, sizeof(szItems), "%d item%s", lItems, lItems == 1 ? "" : "s");
            else
                SDL_strlcpy(szItems, "None", sizeof(szItems));
            for (int i = 0; i != LoadoutEquipmentCount(); i++) {
                if (!LoadoutEquipmentOn(i))
                    continue;
                if (szDetail[0])
                    SDL_strlcat(szDetail, ", ", sizeof(szDetail));
                SDL_strlcat(szDetail, SentenceCase(LoadoutEquipmentName(i)), sizeof(szDetail));
            }
            DrawLoadoutCard(pDraw, Min, Max, fCover, bHovered, true, "EQUIPMENT", 0, 0, false, false, 0, szItems, szDetail);
        } else {
            DrawLoadoutCard(pDraw, Min, Max, fCover, bHovered, true, "GAMEMODE", 0, 0, false, false, 0, SentenceCase(pModeMod->szGamemodeTitle), "Settings");
        }
    }
    y += fCardsH + Scaled(16.0f);

    // Start, a bar of its own under the loadout.
    {
        const ImVec2 Min(fLeft, y);
        const ImVec2 Max(fRight, y + fStartH);
        const bool bCan = CanPlay();
        const bool bHovered = QuickHovered(Min, Max, bLive && bCan);
        QuickTrackHover(QUICK_START, bHovered);
        if (bCan) {
            NavAdd(&s_QuickNav, QUICK_START, Min, Max);
            if (QuickClicked(bHovered))
                StartGame(true);
        }
        QuickBack(pDraw);
        pDraw->AddRectFilled(Min, Max, bCan ? COLOR_TEXT : COLOR_TRACK);
        QuickFront(pDraw);
        const char *pszStart = "START MISSION";
        const float fSize = Scaled(19.0f);
        const float fTrack = Scaled(3.2f);
        const float w = TrackedTextWidth(fSize, pszStart, fTrack);
        const float fCentreY = (Min.y + Max.y) * 0.5f;
        TrackedTextAt(pDraw, fSize, ImVec2((Min.x + Max.x - w) * 0.5f, fCentreY - fSize * 0.55f), LerpColor(COLOR_ON_INK, COLOR_ON_RED, QuickCover(Min, Max, bLive && bCan && nav.lQuickFocus == QUICK_START)), pszStart, fTrack, WEIGHT_BOLD);
    }

    if (!bLive) {
        DrawQuickPanel(pDraw, Origin, Area, fLeft, fRight, fTop, fBottom);
        QuickFinishLayers(pDraw, true);
        return;
    }
    QuickFinishLayers(pDraw, false);

    // The keys: Left and Right change a value in place, else they move like
    // Up and Down; Enter opens a card's picker or goes on to Start.
    if (!NavHas(s_QuickNav, nav.lQuickFocus))
        nav.lQuickFocus = QUICK_MISSION;
    const int32 lHorizontal = s_Input.bLeft ? -1 : (s_Input.bRight ? 1 : 0);
    if (lHorizontal) {
        if (nav.lQuickFocus == QUICK_MISSION)
            SetQuickMission(s_iMission + lHorizontal);
        else
            nav.lQuickFocus = NavStep(s_QuickNav, nav.lQuickFocus, lHorizontal, 0);
    } else if (s_Input.bUp || s_Input.bDown) {
        nav.lQuickFocus = NavStep(s_QuickNav, nav.lQuickFocus, 0, s_Input.bDown ? 1 : -1);
    }
    if (s_Input.bTabPrev || s_Input.bTabNext)
        SetLoadoutSlot(S.lLoadoutSlot + (s_Input.bTabNext ? 1 : -1));
    if (s_Input.bAccept) {
        if (FocusedSegment(QUICK_DIFFICULTY) >= 0)
            SetQuickDifficulty(FocusedSegment(QUICK_DIFFICULTY));
        else if (FocusedSegment(QUICK_SLOT) >= 0)
            SetLoadoutSlot(FocusedSegment(QUICK_SLOT));
        else if (nav.lQuickFocus == QUICK_GAMEMODE && lModes > 1)
            ModManagerSetActiveGamemodeChoice((ModManagerActiveGamemodeChoice() + 1) % lModes);
        else if (nav.lQuickFocus >= QUICK_PISTOL && nav.lQuickFocus <= QUICK_MODE)
            lOpen = nav.lQuickFocus;
        else if (nav.lQuickFocus == QUICK_NOTORIETY)
            bOpenNotoriety = true;
        else if (nav.lQuickFocus == QUICK_START && CanPlay())
            StartGame(true);
        else if (nav.lQuickFocus == QUICK_BACK)
            bGoBack = true;
        else if (NavHas(s_QuickNav, QUICK_START))
            nav.lQuickFocus = QUICK_START;
    }
    if (bGoBack) {
        nav.lQuickFocus = QUICK_MISSION;
        Back();
        return;
    }
    if (s_Input.bStart && CanPlay())
        StartGame(true);
    if (bOpenNotoriety)
        lOpen = QUICK_NOTORIETY;
    if (lOpen == QUICK_MODE) {
        OpenModPage(lModeMod);
        s_Launcher.eScreen = LAUNCHER_SCREEN_MODS;
    } else if (lOpen >= 0) {
        nav.lQuickFocus = lOpen;
        OpenQuickPanel(lOpen);
        s_Input.bAccept = false;
    }
}

} // namespace LauncherUI
