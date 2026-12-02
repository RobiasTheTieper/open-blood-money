// Core touch screen input state machine, adaptive layout, multi-touch gesture
// routing, and virtual gamepad synthesis (touchcontrolssdl.h).
//
// Kept free of game-object and ImGui headers so unit tests can exercise every
// gesture, safe-area layout, and controller handoff headlessly.

#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/settingssdl.h"
#include "mobile/haptics.h"
#include <math.h>
#include <string.h>

namespace {

enum {
    TOUCH_MAX_FINGERS = 10,
    TOUCH_MAX_RIPPLES = 4,
    TOUCH_PULSE_HOLD_FRAMES = 2,
    TOUCH_PULSE_GAP_FRAMES = 1,
    // Reprisal gestures: a quick tap on the look side, a long press on the
    // weapon panel, and three fingers landing together.
    TOUCH_TAP_MAX_MS = 200,
    TOUCH_PANEL_HOLD_MS = 350,
    TOUCH_TRIPLE_WINDOW_MS = 250,
    TOUCH_TRIPLE_TAP_MAX_MS = 400
};

// Fractions of the screen height.
static const float TOUCH_TAP_SLOP = 0.02f;
static const float TOUCH_TRIPLE_SWIPE = 0.08f;

enum EFingerRole {
    FINGER_ROLE_NONE = 0,
    FINGER_ROLE_STICK,
    FINGER_ROLE_LOOK,
    FINGER_ROLE_BUTTON,
    FINGER_ROLE_INV_SWIPE,
    FINGER_ROLE_MENU_TOUCH,
    FINGER_ROLE_PINCH,
    FINGER_ROLE_MOVIE_TAP,
    // Reprisal: the weapon panel (tap holsters, long press holds Square) and a
    // finger of the three-finger pause gesture.
    FINGER_ROLE_PANEL,
    FINGER_ROLE_GESTURE
};

struct SFingerTrack {
    bool bActive;
    SDL_FingerID Id;
    EFingerRole eRole;
    ETouchButtonIdSDL eButton;
    float fStartX;
    float fStartY;
    float fX;
    float fY;
    float fDragAccumX;
    float fDragAccumY;
    uint64 lDownMs;
    float fHeldSeconds;
    bool bHoldTriggered;
    bool bSwiped;
};

struct SPulseState {
    int32 lQueued;
    int32 lHoldFrames;
    int32 lGapFrames;
};

struct STouchCoreState {
    int32 lForceSupported; // -1 = platform default/env, 0 = off, 1 = on
    bool bGamepadConnected;
    bool bExternalInputActive;
    void (*fnHaptic)(int32 lStrength);

    STouchViewportSDL Viewport;
    STouchContextSDL Context;
    ETouchModeSDL ePrevMode;
    float fUnit;

    STouchButtonRectSDL aButtons[TOUCH_BTN_COUNT];
    float afButtonPress[TOUCH_BTN_COUNT];
    STouchStickStateSDL Stick;
    STouchStickStateSDL LookStick;

    SFingerTrack aFingers[TOUCH_MAX_FINGERS];
    SPulseState aPulses[PAD_BUTTON_COUNT];

    // Latched toggles and special hold states.
    bool bSneakToggled;
    bool bInstinctToggled;
    bool bInstinctHeldFinger;
    bool bInventoryLatched;
    float fInventoryLatchAge;
    bool bInventorySeenOpen;
    bool bActionListLatched;
    bool bPickupListLatched;
    bool bContainerListLatched;

    // Throw hold progress (0..1 over 0.7s).
    float fThrowCharge;

    // Movie/cutscene tap-to-reveal skip prompt timer.
    float fSkipPromptTimer;

    // Direct-touch camera look accumulator (normalized screen heights) and
    // per-frame latched values read across all ZSysInput::Update polls.
    float fLookAccumX;
    float fLookAccumY;
    float fLatchedLookX;
    float fLatchedLookY;
    bool bLatchedDirectLook;

    // Map / newspaper pan accumulator and latched analog velocity.
    float fPanAccumX;
    float fPanAccumY;
    float fLatchedPanX;
    float fLatchedPanY;

    // Pinch zoom state (for map, newspaper, scope, binoculars, 1st person).
    float fPinchLastDist;
    float fPinchZoomAccum;
    float fLatchedMapZoom;

    // Pending menu direct-touch tap (consumed once per frame by touchcontrolssdl.cpp).
    STouchMenuTapSDL PendingMenuTap;

    // Visual tap ripples.
    STouchRippleSDL aRipples[TOUCH_MAX_RIPPLES];
    int32 lNextRipple;

    // Three-finger pause gesture: its fingers hold FINGER_ROLE_GESTURE.
    bool bTripleFired;
    uint64 lTripleStartMs;
};

static STouchCoreState s_Touch = { -1 };

static float Clampf(float fVal, float fMin, float fMax)
{
    if (fVal < fMin)
        return fMin;
    if (fVal > fMax)
        return fMax;
    return fVal;
}

static float Hypotf(float fX, float fY)
{
    return SDL_sqrtf(fX * fX + fY * fY);
}

static void TriggerHaptic(int32 lStrength)
{
    if (!Settings().bTouchHaptics)
        return;
    if (s_Touch.fnHaptic)
        s_Touch.fnHaptic(lStrength);
}

static void SpawnRipple(float fX, float fY)
{
    STouchRippleSDL &R = s_Touch.aRipples[s_Touch.lNextRipple % TOUCH_MAX_RIPPLES];
    s_Touch.lNextRipple = (s_Touch.lNextRipple + 1) % TOUCH_MAX_RIPPLES;
    R.bActive = true;
    R.fX = fX;
    R.fY = fY;
    R.fAge = 0.0f;
}

static void QueuePulse(EPadButton eButton, int32 lCount = 1)
{
    if (eButton < 0 || eButton >= PAD_BUTTON_COUNT || lCount <= 0)
        return;
    SPulseState &P = s_Touch.aPulses[eButton];
    P.lQueued = SDL_min(P.lQueued + lCount, 6);
}

static void StepPulses()
{
    for (int32 i = 0; i < PAD_BUTTON_COUNT; i++) {
        SPulseState &P = s_Touch.aPulses[i];
        if (P.lHoldFrames > 0) {
            P.lHoldFrames--;
            if (P.lHoldFrames == 0 && P.lQueued > 0)
                P.lGapFrames = TOUCH_PULSE_GAP_FRAMES;
        } else if (P.lGapFrames > 0) {
            P.lGapFrames--;
        } else if (P.lQueued > 0) {
            P.lQueued--;
            P.lHoldFrames = TOUCH_PULSE_HOLD_FRAMES;
        }
    }
}

static void SetCircleButton(ETouchButtonIdSDL eId, float fCx, float fCy, float fRadius, float fAlpha, const char *pszLabel,
    bool bHighlighted = false, bool bActive = false, bool bEnabled = true)
{
    STouchButtonRectSDL &B = s_Touch.aButtons[eId];
    B.eId = eId;
    B.bVisible = true;
    B.bCircle = true;
    B.bEnabled = bEnabled;
    B.bActive = bActive;
    B.bHighlighted = bHighlighted;
    B.fX = fCx;
    B.fY = fCy;
    B.fW = fRadius;
    B.fH = fRadius;
    B.fAlpha = fAlpha;
    B.pszLabel = pszLabel;
}

static void SetPillButton(ETouchButtonIdSDL eId, float fMinX, float fMinY, float fWidth, float fHeight, float fAlpha,
    const char *pszLabel, bool bHighlighted = false, bool bActive = false, bool bEnabled = true)
{
    STouchButtonRectSDL &B = s_Touch.aButtons[eId];
    B.eId = eId;
    B.bVisible = true;
    B.bCircle = false;
    B.bEnabled = bEnabled;
    B.bActive = bActive;
    B.bHighlighted = bHighlighted;
    B.fX = fMinX;
    B.fY = fMinY;
    B.fW = fWidth;
    B.fH = fHeight;
    B.fAlpha = fAlpha;
    B.pszLabel = pszLabel;
}

static void ClampButtonsToSafeArea(float fLeft, float fTop, float fRight, float fBottom)
{
    for (int32 i = 0; i < TOUCH_BTN_COUNT; i++) {
        STouchButtonRectSDL &B = s_Touch.aButtons[i];
        if (!B.bVisible)
            continue;
        if (B.bCircle) {
            const float fR = B.fW;
            if (fRight - fLeft > fR * 2.0f)
                B.fX = Clampf(B.fX, fLeft + fR, fRight - fR);
            if (fBottom - fTop > fR * 2.0f)
                B.fY = Clampf(B.fY, fTop + fR, fBottom - fR);
        } else {
            if (fRight - fLeft > B.fW)
                B.fX = Clampf(B.fX, fLeft, fRight - B.fW);
            if (fBottom - fTop > B.fH)
                B.fY = Clampf(B.fY, fTop, fBottom - B.fH);
        }
    }
}

static void ComputeLayout()
{
    for (int32 i = 0; i < TOUCH_BTN_COUNT; i++) {
        SDL_zero(s_Touch.aButtons[i]);
        s_Touch.aButtons[i].eId = static_cast<ETouchButtonIdSDL>(i);
    }

    const STouchViewportSDL &V = s_Touch.Viewport;
    const STouchContextSDL &C = s_Touch.Context;
    if (V.fWidth <= 1.0f || V.fHeight <= 1.0f || C.eMode == TOUCH_MODE_HIDDEN) {
        s_Touch.Stick.bVisible = false;
        return;
    }

    const SSettingsSDL &S = Settings();
    const float fBaseUnit = Clampf(V.fHeight / 400.0f, 0.72f, 1.45f);
    const float u = fBaseUnit * Clampf(S.fTouchScale, 0.7f, 1.4f);
    s_Touch.fUnit = u;

    const float fPad = 10.0f * fBaseUnit;
    const float fLeft = SDL_max(V.fSafeLeft + 4.0f * fBaseUnit, fPad);
    const float fRight = V.fWidth - SDL_max(V.fSafeRight + 4.0f * fBaseUnit, fPad);
    const float fTop = SDL_max(V.fSafeTop + 4.0f * fBaseUnit, 8.0f * fBaseUnit);
    const float fBottom = V.fHeight - SDL_max(V.fSafeBottom + 4.0f * fBaseUnit, fPad);

    s_Touch.Stick.bVisible = false;
    s_Touch.Stick.fRadius = 50.0f * u;
    // Place the resting thumbstick cleanly to the right of the bottom-left
    // health/suspicion bar (or the wider circular Reprisal minimap) so nothing overlaps.
    const float fStickLeftPad = C.bCompassVisible ? 114.0f : 148.0f;
    s_Touch.Stick.fHomeX = Clampf(fLeft + s_Touch.Stick.fRadius + fStickLeftPad * u, fLeft + s_Touch.Stick.fRadius, V.fWidth * 0.36f);
    if (S.bTouchLeftHanded && C.eMode == TOUCH_MODE_GAMEPLAY)
        s_Touch.Stick.fHomeX = fLeft + fRight - s_Touch.Stick.fHomeX;
    s_Touch.Stick.fHomeY = Clampf(fBottom - s_Touch.Stick.fRadius - 18.0f * u, fTop + s_Touch.Stick.fRadius + 60.0f * u,
        fBottom - s_Touch.Stick.fRadius);
    if (C.bReprisalLayout && C.eMode == TOUCH_MODE_GAMEPLAY) {
        s_Touch.Stick.fRadius = V.fHeight * .125f * S.fTouchScale;
        const float x = SDL_max(.28f * V.fHeight, fLeft + s_Touch.Stick.fRadius);
        s_Touch.Stick.fHomeX = S.bTouchLeftHanded ? V.fWidth - x : x;
        s_Touch.Stick.fHomeY = SDL_min(.70f * V.fHeight, fBottom - s_Touch.Stick.fRadius);
    }
    if (!s_Touch.Stick.bActive) {
        s_Touch.Stick.fOriginX = s_Touch.Stick.fHomeX;
        s_Touch.Stick.fOriginY = s_Touch.Stick.fHomeY;
        s_Touch.Stick.fThumbX = s_Touch.Stick.fHomeX;
        s_Touch.Stick.fThumbY = s_Touch.Stick.fHomeY;
    }

    switch (C.eMode) {
    case TOUCH_MODE_GAMEPLAY: {
        s_Touch.Stick.bVisible = !C.bKeyhole && !C.bInCloset;

        // Top-right compact utility strip: PAUSE at the top-right corner, and
        // MAP | BRIEF | 1ST shifted clear of the vanilla compass when visible.
        const float fPillH = 26.0f * u;
        const float fGap = 6.0f * u;
        const float fTopY = fTop + 2.0f * u;
        const float fPauseW = 34.0f * u;
        const float fCamW = 44.0f * u;
        const float fBriefW = 46.0f * u;
        const float fMapW = 42.0f * u;
        float fCurX = fRight - fPauseW;
        SetPillButton(TOUCH_BTN_PAUSE, fCurX, fTopY, fPauseW, fPillH, 0.85f, "PAUSE");
        if (C.bCompassVisible)
            fCurX -= 118.0f * u;
        if (C.bFirstPersonAllowed || C.bFirstPerson) {
            fCurX -= fGap + fCamW;
            SetPillButton(TOUCH_BTN_CAMERA, fCurX, fTopY, fCamW, fPillH, 0.85f, C.bFirstPerson ? "3RD" : "1ST",
                C.bFirstPerson, C.bFirstPerson);
        }
        fCurX -= fGap + fBriefW;
        SetPillButton(TOUCH_BTN_BRIEFING, fCurX, fTopY, fBriefW, fPillH, 0.82f, "BRIEF");
        if (!C.bKeyhole) {
            fCurX -= fGap + fMapW;
            SetPillButton(TOUCH_BTN_MAP, fCurX, fTopY, fMapW, fPillH, 0.85f, "MAP");
        }

        // Left-side stealth / instinct / zoom / optional left-fire buttons.
        // Lift slightly higher when the circular Reprisal minimap replaces the compass.
        const float fLeftRowY = s_Touch.Stick.fHomeY - s_Touch.Stick.fRadius - (C.bCompassVisible ? 30.0f : 56.0f) * u;
        if (!C.bKeyhole && !C.bInCloset) {
            const bool bCrouched = C.bCrouching || s_Touch.bSneakToggled;
            SetCircleButton(TOUCH_BTN_SNEAK, fLeft + 26.0f * u, fLeftRowY, 23.0f * u, bCrouched ? 1.0f : 0.85f, "SNEAK",
                bCrouched, bCrouched);
            if (C.bHasInstinct) {
                const bool bInstinct = s_Touch.bInstinctToggled || s_Touch.bInstinctHeldFinger;
                SetCircleButton(TOUCH_BTN_INSTINCT, fLeft + 80.0f * u, fLeftRowY, 22.0f * u, bInstinct ? 1.0f : 0.85f,
                    "INSTINCT", bInstinct, bInstinct);
            }
            if (S.bTouchLeftFire) {
                SetCircleButton(TOUCH_BTN_FIRE_LEFT, fLeft + 30.0f * u, fLeftRowY - 58.0f * u, 27.0f * u, 0.92f,
                    C.bHasWeapon ? "FIRE" : "STRIKE", C.bHasWeapon);
            }
        }
        if (C.bScoped || C.bBinoculars || C.bFirstPerson) {
            const float fZoomX = fLeft + 26.0f * u;
            const float fZoomMidY = (fTop + fLeftRowY) * 0.5f;
            SetCircleButton(TOUCH_BTN_ZOOM_IN, fZoomX, fZoomMidY - 26.0f * u, 21.0f * u, 0.92f, "ZOOM +", true);
            SetCircleButton(TOUCH_BTN_ZOOM_OUT, fZoomX, fZoomMidY + 26.0f * u, 21.0f * u, 0.92f, "ZOOM -", true);
        }

        // Right-thumb ergonomic arc, lifted cleanly above the bottom-right
        // weapon silhouette and ammo readout.
        const float fFireX = fRight - 46.0f * u;
        const float fFireY = fBottom - 148.0f * u;

        if (!C.bKeyhole && !C.bInCloset) {
            const char *pszFire = C.bHasFirearm ? "FIRE" : (C.bHasWeapon ? "ATTACK" : "STRIKE");
            SetCircleButton(TOUCH_BTN_FIRE, fFireX, fFireY, 32.0f * u, C.bHasWeapon ? 1.0f : 0.82f, pszFire,
                C.bHasWeapon || C.bScoped);
        }

        if (C.bHasFirearm && !C.bScoped && !C.bBinoculars && !C.bKeyhole && !C.bInCloset) {
            SetCircleButton(TOUCH_BTN_RELOAD, fFireX - 52.0f * u, fFireY - 52.0f * u, 21.0f * u, 0.88f, "RELOAD");
        }

        const char *pszAction = C.bHasAction && C.szActionLabel[0] ? C.szActionLabel : "ACTION";
        SetCircleButton(TOUCH_BTN_ACTION, fFireX - 72.0f * u, fFireY + 14.0f * u, 27.0f * u, C.bHasAction ? 1.0f : 0.42f,
            pszAction, C.bHasAction);

        if (C.bHasPickup && !C.bScoped && !C.bBinoculars && !C.bKeyhole && !C.bInCloset) {
            const char *pszPickup = C.szPickupLabel[0] ? C.szPickupLabel : "PICKUP";
            SetCircleButton(TOUCH_BTN_PICKUP, fFireX - 134.0f * u, fFireY + 46.0f * u, 24.0f * u, 1.0f, pszPickup, true);
        }

        if (!C.bKeyhole && !C.bInCloset) {
            const bool bScopeExit = C.bScoped || C.bBinoculars;
            // Tuck HOLSTER and ITEMS neatly inward of the bottom-right weapon box.
            const float fHolsterOffset = C.bCompassVisible ? 166.0f : 122.0f;
            SetCircleButton(TOUCH_BTN_HOLSTER, fFireX - fHolsterOffset * u, fBottom - 36.0f * u, 21.0f * u,
                (bScopeExit || C.bHasItem) ? 0.92f : 0.55f, bScopeExit ? "EXIT" : "HOLSTER", bScopeExit);
            if (!bScopeExit) {
                SetCircleButton(TOUCH_BTN_INVENTORY, fFireX - (fHolsterOffset + 56.0f) * u, fBottom - 36.0f * u, 21.0f * u,
                    0.88f, "ITEMS");
            }
        }

        const bool bShowDrop = C.bHasDrop || C.bDragging || C.bHumanShield || C.bKeyhole || C.bInCloset;
        if (bShowDrop) {
            const char *pszDrop = (C.bKeyhole || C.bInCloset) ? "EXIT" : ((C.bDragging || C.bHumanShield) ? "RELEASE" : "DROP");
            if (C.szDropLabel[0] && !C.bKeyhole && !C.bInCloset)
                pszDrop = C.szDropLabel;
            SetCircleButton(TOUCH_BTN_DROP, fFireX + 2.0f * u, fFireY - 66.0f * u, 21.0f * u, 0.96f, pszDrop, true);
        }

        // Reprisal throws only items made for it (coins, knives): no firearm throw.
        if (C.bCanThrow && !(C.bReprisalLayout && C.bHasFirearm) && !C.bScoped && !C.bBinoculars && !C.bKeyhole && !C.bInCloset) {
            SetCircleButton(TOUCH_BTN_THROW, fFireX - 110.0f * u, fFireY - 34.0f * u, 21.0f * u, 0.94f, "THROW",
                C.bIsThrowing || s_Touch.fThrowCharge > 0.0f, s_Touch.fThrowCharge > 0.0f);
        }
        break;
    }

    case TOUCH_MODE_INVENTORY: {
        const float fArrowW = 44.0f * u;
        const float fArrowH = 68.0f * u;
        const float fMidY = (fTop + fBottom) * 0.5f - fArrowH * 0.5f;
        SetPillButton(TOUCH_BTN_INV_PREV, fLeft + 6.0f * u, fMidY, fArrowW, fArrowH, 0.92f, "<");
        SetPillButton(TOUCH_BTN_INV_NEXT, fRight - fArrowW - 6.0f * u, fMidY, fArrowW, fArrowH, 0.92f, ">");
        const float fEquipW = 148.0f * u;
        const float fEquipH = 38.0f * u;
        SetPillButton(TOUCH_BTN_INV_EQUIP, (V.fWidth - fEquipW) * 0.5f, fBottom - fEquipH - 12.0f * u, fEquipW, fEquipH,
            1.0f, "EQUIP / CLOSE", true);
        break;
    }

    case TOUCH_MODE_ACTION_LIST: {
        // Right-side vertical selector for multi-action, pickup, and container lists.
        const float fBtnR = 25.0f * u;
        const float fColX = fRight - fBtnR - 14.0f * u;
        const float fMidY = (fTop + fBottom) * 0.5f;
        SetCircleButton(TOUCH_BTN_LIST_UP, fColX, fMidY - 58.0f * u, fBtnR, 0.95f, "UP");
        SetCircleButton(TOUCH_BTN_LIST_DOWN, fColX, fMidY + 4.0f * u, fBtnR, 0.95f, "DOWN");
        const float fConfirmW = 104.0f * u;
        const float fConfirmH = 36.0f * u;
        SetPillButton(TOUCH_BTN_LIST_CONFIRM, fRight - fConfirmW - 10.0f * u, fBottom - fConfirmH - 12.0f * u, fConfirmW,
            fConfirmH, 1.0f, "SELECT", true);
        break;
    }

    case TOUCH_MODE_MAP: {
        const float fPillH = 28.0f * u;
        const float fGap = 7.0f * u;
        // Clear the vanilla compass at top-right when visible, and stack the
        // floor switcher vertically in the left margin above the health/minimap area.
        const float fTopY = fTop + (C.bCompassVisible ? 38.0f : 4.0f) * u;
        const float fPillW = 72.0f * u;
        const float fRightColX = fRight - fPillW;
        SetPillButton(TOUCH_BTN_MAP_CLOSE, fRightColX, fTopY, fPillW, fPillH, 0.96f, "CLOSE", true);
        SetPillButton(TOUCH_BTN_MAP_LEGEND, fRightColX, fTopY + fPillH + fGap, fPillW, fPillH, 0.90f, "LEGEND");
        SetPillButton(TOUCH_BTN_MAP_LIST, fRightColX, fTopY + (fPillH + fGap) * 2.0f, fPillW, fPillH, 0.90f, "AREAS");

        const float fFloorW = 74.0f * u;
        const float fFloorH = 32.0f * u;
        const float fFloorMidY = (fTop + fBottom) * 0.5f;
        SetPillButton(TOUCH_BTN_MAP_FLOOR_UP, fLeft + 6.0f * u, fFloorMidY - fFloorH - fGap * 0.5f, fFloorW, fFloorH,
            0.90f, "FLOOR +");
        SetPillButton(TOUCH_BTN_MAP_FLOOR_DOWN, fLeft + 6.0f * u, fFloorMidY + fGap * 0.5f, fFloorW, fFloorH, 0.90f,
            "FLOOR -");

        const float fZoomR = 23.0f * u;
        const float fZoomX = fRight - fZoomR - 10.0f * u;
        SetCircleButton(TOUCH_BTN_MAP_ZOOM_IN, fZoomX, fBottom - fZoomR * 3.2f - 14.0f * u, fZoomR, 0.92f, "+");
        SetCircleButton(TOUCH_BTN_MAP_ZOOM_OUT, fZoomX, fBottom - fZoomR - 8.0f * u, fZoomR, 0.92f, "-");
        break;
    }

    case TOUCH_MODE_MENU: {
        // Compact bottom-right primary actions + compact bottom-left D-pad for
        // menus, sliders, and PS2-mode screens without covering centered text.
        const float fPillH = 32.0f * u;
        const float fGap = 8.0f * u;
        const float fSelW = 86.0f * u;
        const float fBackW = 74.0f * u;
        const float fBotY = fBottom - fPillH - 6.0f * u;
        SetPillButton(TOUCH_BTN_MENU_SELECT, fRight - fSelW - 4.0f * u, fBotY, fSelW, fPillH, 0.94f, "SELECT", true);
        if (!C.bTitleScreen) {
            SetPillButton(TOUCH_BTN_MENU_BACK, fRight - fSelW - fGap - fBackW - 4.0f * u, fBotY, fBackW, fPillH, 0.88f,
                "BACK");
        }
        if (C.bCanTabNav) {
            const float fTabW = 42.0f * u;
            const float fTabH = 26.0f * u;
            SetPillButton(TOUCH_BTN_MENU_L1, fLeft + 4.0f * u, fTop + 4.0f * u, fTabW, fTabH, 0.85f, "L1");
            SetPillButton(TOUCH_BTN_MENU_R1, fRight - fTabW - 4.0f * u, fTop + 4.0f * u, fTabW, fTabH, 0.85f, "R1");
        }
        if (!C.bTitleScreen) {
            const float fCell = 30.0f * u;
            const float fPadGap = 4.0f * u;
            const float fBaseX = fLeft + 4.0f * u;
            const float fBaseY = fBottom - fCell * 2.0f - fPadGap - 6.0f * u;
            SetPillButton(TOUCH_BTN_MENU_UP, fBaseX + fCell + fPadGap, fBaseY, fCell, fCell, 0.72f, "^");
            SetPillButton(TOUCH_BTN_MENU_LEFT, fBaseX, fBaseY + fCell + fPadGap, fCell, fCell, 0.72f, "<");
            SetPillButton(TOUCH_BTN_MENU_DOWN, fBaseX + fCell + fPadGap, fBaseY + fCell + fPadGap, fCell, fCell, 0.72f,
                "v");
            SetPillButton(TOUCH_BTN_MENU_RIGHT, fBaseX + (fCell + fPadGap) * 2.0f, fBaseY + fCell + fPadGap, fCell, fCell,
                0.72f, ">");
        }
        break;
    }

    case TOUCH_MODE_NEWSPAPER: {
        const float fPillW = 114.0f * u;
        const float fPillH = 34.0f * u;
        SetPillButton(TOUCH_BTN_NEWS_CONTINUE, fRight - fPillW - 6.0f * u, fBottom - fPillH - 8.0f * u, fPillW, fPillH,
            0.96f, "CONTINUE", true);
        const float fZoomR = 22.0f * u;
        const float fZoomX = fLeft + fZoomR + 8.0f * u;
        SetCircleButton(TOUCH_BTN_NEWS_ZOOM_IN, fZoomX, fBottom - fZoomR * 3.2f - 14.0f * u, fZoomR, 0.90f, "+");
        SetCircleButton(TOUCH_BTN_NEWS_ZOOM_OUT, fZoomX, fBottom - fZoomR - 8.0f * u, fZoomR, 0.90f, "-");
        break;
    }

    case TOUCH_MODE_MOVIE: {
        if (s_Touch.fSkipPromptTimer > 0.0f) {
            const float fSkipW = 104.0f * u;
            const float fSkipH = 34.0f * u;
            const float fAlpha = Clampf(s_Touch.fSkipPromptTimer * 2.0f, 0.0f, 1.0f);
            SetPillButton(TOUCH_BTN_SKIP, fRight - fSkipW - 8.0f * u, fBottom - fSkipH - 10.0f * u, fSkipW, fSkipH,
                fAlpha, "SKIP", true);
        }
        break;
    }

    case TOUCH_MODE_DEATH: {
        if (C.bLastStand) {
            const float fFireX = fRight - 56.0f * u;
            const float fFireY = fBottom - 110.0f * u;
            SetCircleButton(TOUCH_BTN_FIRE, fFireX, fFireY, 34.0f * u, 1.0f, "FIRE", true);
            SetPillButton(TOUCH_BTN_PAUSE, fRight - 64.0f * u, fTop + 4.0f * u, 60.0f * u, 28.0f * u, 0.88f, "SKIP");
        } else {
            const float fContW = 120.0f * u;
            const float fContH = 36.0f * u;
            SetPillButton(TOUCH_BTN_CONTINUE, fRight - fContW - 8.0f * u, fBottom - fContH - 10.0f * u, fContW, fContH,
                0.96f, "CONTINUE", true);
        }
        break;
    }

    default:
        break;
    }

    if (C.eMode == TOUCH_MODE_GAMEPLAY) {
        if (C.bReprisalLayout) {
            // Reprisal anchors its two thumb zones to opposite edges. Their
            // separation grows on wide phones while each cluster retains its shape.
            // The left column holds the contextual action and drop; pick up sits
            // beside the aim button. Holding Square (the holster button or a long
            // press on the weapon panel) opens the inventory, so it has no button.
            struct Anchor {
                ETouchButtonIdSDL id;
                float x, y;
            };
            static const Anchor anchors[] = {
                { TOUCH_BTN_PAUSE, .127f, .026f }, { TOUCH_BTN_BRIEFING, .257f, .026f },
                { TOUCH_BTN_MAP, -.229f, .211f }, { TOUCH_BTN_CAMERA, -.433f, .418f },
                { TOUCH_BTN_FIRE, -.228f, .472f }, { TOUCH_BTN_FIRE_LEFT, .32f, .482f },
                { TOUCH_BTN_RELOAD, -.162f, .718f }, { TOUCH_BTN_HOLSTER, -.217f, .872f },
                { TOUCH_BTN_ACTION, .32f, .34f }, { TOUCH_BTN_PICKUP, -.593f, .444f },
                { TOUCH_BTN_DROP, .48f, .436f },
                { TOUCH_BTN_THROW, -.78f, .53f }, { TOUCH_BTN_SNEAK, -.60f, .872f },
                { TOUCH_BTN_INSTINCT, -.412f, .947f }, { TOUCH_BTN_ZOOM_IN, .09f, .27f },
                { TOUCH_BTN_ZOOM_OUT, .09f, .41f }
            };
            for (const Anchor &anchor : anchors) {
                STouchButtonRectSDL &button = s_Touch.aButtons[anchor.id];
                button.fX = (anchor.x < 0 ? V.fWidth : 0) + anchor.x * V.fHeight;
                button.fY = anchor.y * V.fHeight;
                if (anchor.id == TOUCH_BTN_CAMERA || anchor.id == TOUCH_BTN_MAP)
                    button.bCircle = true;
                if (!button.bCircle)
                    button.fW = button.fH = .094f * V.fHeight * S.fTouchScale;
                else
                    button.fW = button.fH = (anchor.id == TOUCH_BTN_MAP && !C.bCompassVisible ? .135f : (anchor.id == TOUCH_BTN_FIRE ? .09f : .05f)) * V.fHeight * S.fTouchScale;
            }
            // The contextual action shows only while there is one to perform.
            s_Touch.aButtons[TOUCH_BTN_ACTION].bVisible = C.bHasAction;
            s_Touch.aButtons[TOUCH_BTN_INVENTORY].bVisible = false;
        }
        for (int i = 0; i <= TOUCH_BTN_PAUSE; ++i) {
            STouchButtonRectSDL &button = s_Touch.aButtons[i];
            if (C.bReprisalLayout) {
                if (S.touchHidden[i] && i != TOUCH_BTN_PAUSE)
                    button.bVisible = false;
                // The layout editor's per-button scale (about the centre) and opacity.
                const float fScale = S.touchButtonScale[i] > 0.0f ? Clampf(S.touchButtonScale[i], TOUCH_BUTTON_SCALE_MIN, TOUCH_BUTTON_SCALE_MAX) : 1.0f;
                const float fOpacity = S.touchButtonOpacity[i] > 0.0f ? Clampf(S.touchButtonOpacity[i], TOUCH_BUTTON_OPACITY_MIN, TOUCH_BUTTON_OPACITY_MAX) : 1.0f;
                if (!button.bCircle) {
                    button.fX -= button.fW * (fScale - 1.0f) * 0.5f;
                    button.fY -= button.fH * (fScale - 1.0f) * 0.5f;
                }
                button.fW *= fScale;
                button.fH *= fScale;
                button.fAlpha *= fOpacity;
            }
            if (S.bTouchLeftHanded)
                button.fX = fLeft + fRight - button.fX - (button.bCircle ? 0 : button.fW);
            button.fX += S.touchOffset[i][0] * (fRight - fLeft);
            button.fY += S.touchOffset[i][1] * (fBottom - fTop);
        }
    }
    ClampButtonsToSafeArea(fLeft, fTop, fRight, fBottom);
}

static ETouchButtonIdSDL HitTestButton(float fX, float fY)
{
    ETouchButtonIdSDL eBest = TOUCH_BTN_NONE;
    float fBestDistSq = 1e30f;
    const float fPad = 6.0f * SDL_max(s_Touch.fUnit, 0.75f);

    for (int32 i = 0; i < TOUCH_BTN_COUNT; i++) {
        const STouchButtonRectSDL &B = s_Touch.aButtons[i];
        // A button too faint to draw must not take touches either.
        if (!B.bVisible || !B.bEnabled || B.fAlpha <= 0.01f)
            continue;
        if (B.bCircle) {
            const float fDx = fX - B.fX;
            const float fDy = fY - B.fY;
            const float fR = B.fW + fPad;
            const float fDistSq = fDx * fDx + fDy * fDy;
            if (fDistSq <= fR * fR && fDistSq < fBestDistSq) {
                fBestDistSq = fDistSq;
                eBest = B.eId;
            }
        } else {
            if (fX >= B.fX - fPad && fX <= B.fX + B.fW + fPad && fY >= B.fY - fPad && fY <= B.fY + B.fH + fPad) {
                const float fCx = B.fX + B.fW * 0.5f;
                const float fCy = B.fY + B.fH * 0.5f;
                const float fDx = fX - fCx;
                const float fDy = fY - fCy;
                const float fDistSq = fDx * fDx + fDy * fDy;
                if (fDistSq < fBestDistSq) {
                    fBestDistSq = fDistSq;
                    eBest = B.eId;
                }
            }
        }
    }
    return eBest;
}

static bool ReprisalGameplay()
{
    return s_Touch.Context.eMode == TOUCH_MODE_GAMEPLAY && s_Touch.Context.bReprisalLayout;
}

// The Reprisal HUD's bottom-centre weapon panel (hud_style's reprisal.lua
// draw_weapon): 0.42 heights wide and 0.158 tall, lower on wider phones.
static bool InWeaponPanel(float fX, float fY)
{
    const STouchViewportSDL &V = s_Touch.Viewport;
    if (V.fWidth <= 1.0f || V.fHeight <= 1.0f)
        return false;
    const float fPhone = Clampf((V.fWidth / V.fHeight - 16.0f / 9.0f) / (1920.0f / 886.0f - 16.0f / 9.0f), 0.0f, 1.0f);
    const float fHalfW = V.fHeight * 0.21f;
    const float fTop = V.fHeight * (0.795f + 0.009f * fPhone);
    return fX >= V.fWidth * 0.5f - fHalfW && fX <= V.fWidth * 0.5f + fHalfW && fY >= fTop && fY <= fTop + V.fHeight * 0.158f;
}

static SFingerTrack *FindFinger(SDL_FingerID Id)
{
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        if (s_Touch.aFingers[i].bActive && s_Touch.aFingers[i].Id == Id)
            return &s_Touch.aFingers[i];
    }
    return 0;
}

static SFingerTrack *AllocFinger(SDL_FingerID Id)
{
    if (SFingerTrack *pExisting = FindFinger(Id))
        return pExisting;
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        if (!s_Touch.aFingers[i].bActive) {
            SDL_zero(s_Touch.aFingers[i]);
            s_Touch.aFingers[i].bActive = true;
            s_Touch.aFingers[i].Id = Id;
            s_Touch.aFingers[i].eButton = TOUCH_BTN_NONE;
            return &s_Touch.aFingers[i];
        }
    }
    return 0;
}

static SFingerTrack *FindFingerByRole(EFingerRole eRole)
{
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        if (s_Touch.aFingers[i].bActive && s_Touch.aFingers[i].eRole == eRole)
            return &s_Touch.aFingers[i];
    }
    return 0;
}

static bool IsButtonHeldByFinger(ETouchButtonIdSDL eButton)
{
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        if (s_Touch.aFingers[i].bActive && s_Touch.aFingers[i].eRole == FINGER_ROLE_BUTTON &&
            s_Touch.aFingers[i].eButton == eButton)
            return true;
    }
    return false;
}

static void UpdateStickFromFinger(STouchStickStateSDL &St, float fX, float fY)
{
    const float fDx = fX - St.fOriginX;
    const float fDy = fY - St.fOriginY;
    const float fDist = SDL_sqrtf(fDx * fDx + fDy * fDy);
    const float fMaxR = SDL_max(St.fRadius, 1.0f);
    if (fDist <= 1e-4f) {
        St.fThumbX = St.fOriginX;
        St.fThumbY = St.fOriginY;
        St.fAxisX = 0.0f;
        St.fAxisY = 0.0f;
        St.fMagnitude = 0.0f;
        return;
    }
    const float fClamped = SDL_min(fDist, fMaxR);
    const float fNx = fDx / fDist;
    const float fNy = fDy / fDist;
    St.fThumbX = St.fOriginX + fNx * fClamped;
    St.fThumbY = St.fOriginY + fNy * fClamped;

    // Tuned inner deadzone + smooth response curve for fine stealth walking
    // while reaching full run cleanly near the outer ring.
    const float fNorm = fClamped / fMaxR;
    const float fDead = 0.08f;
    if (fNorm <= fDead) {
        St.fAxisX = 0.0f;
        St.fAxisY = 0.0f;
        St.fMagnitude = 0.0f;
        return;
    }
    const float fRescaled = (fNorm - fDead) / (1.0f - fDead);
    const float fCurved = SDL_powf(fRescaled, 1.25f);
    St.fMagnitude = fCurved;
    St.fAxisX = fNx * fCurved;
    St.fAxisY = fNy * fCurved;
}

static void ReleaseStick()
{
    s_Touch.Stick.bActive = false;
    s_Touch.Stick.fOriginX = s_Touch.Stick.fHomeX;
    s_Touch.Stick.fOriginY = s_Touch.Stick.fHomeY;
    s_Touch.Stick.fThumbX = s_Touch.Stick.fHomeX;
    s_Touch.Stick.fThumbY = s_Touch.Stick.fHomeY;
    s_Touch.Stick.fAxisX = 0.0f;
    s_Touch.Stick.fAxisY = 0.0f;
    s_Touch.Stick.fMagnitude = 0.0f;
}

static bool ButtonSupportsCameraDrag(ETouchButtonIdSDL eButton)
{
    return eButton == TOUCH_BTN_FIRE || eButton == TOUCH_BTN_FIRE_LEFT || eButton == TOUCH_BTN_THROW;
}

static bool ModeAllowsPinch(ETouchModeSDL eMode)
{
    if (eMode == TOUCH_MODE_MAP || eMode == TOUCH_MODE_NEWSPAPER)
        return true;
    if (eMode == TOUCH_MODE_GAMEPLAY && (s_Touch.Context.bScoped || s_Touch.Context.bBinoculars || s_Touch.Context.bFirstPerson))
        return true;
    return false;
}

static void HandleModeTransition(ETouchModeSDL eOld, ETouchModeSDL eNew)
{
    if (eOld == eNew)
        return;

    if (eNew == TOUCH_MODE_HIDDEN || eNew == TOUCH_MODE_MOVIE || eNew == TOUCH_MODE_DEATH) {
        s_Touch.bSneakToggled = false;
        s_Touch.bInstinctToggled = false;
        s_Touch.bInstinctHeldFinger = false;
        s_Touch.bInventoryLatched = false;
        s_Touch.bInventorySeenOpen = false;
        s_Touch.bActionListLatched = false;
        s_Touch.bPickupListLatched = false;
        s_Touch.bContainerListLatched = false;
        s_Touch.fThrowCharge = 0.0f;
    }
    if (eNew != TOUCH_MODE_GAMEPLAY) {
        s_Touch.bInstinctToggled = false;
        s_Touch.bInstinctHeldFinger = false;
        s_Touch.fThrowCharge = 0.0f;
        ReleaseStick();
    }
    if (eNew == TOUCH_MODE_MOVIE)
        s_Touch.fSkipPromptTimer = 0.0f;

    // Keep fingers that are intentionally holding an action/pickup/holster
    // button open across the transition into its sub-mode.
    const bool bKeepHoldButton = (eOld == TOUCH_MODE_GAMEPLAY && (eNew == TOUCH_MODE_INVENTORY || eNew == TOUCH_MODE_ACTION_LIST)) ||
        ((eOld == TOUCH_MODE_INVENTORY || eOld == TOUCH_MODE_ACTION_LIST) && eNew == TOUCH_MODE_GAMEPLAY);

    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        SFingerTrack &F = s_Touch.aFingers[i];
        if (!F.bActive)
            continue;
        if (bKeepHoldButton && F.eRole == FINGER_ROLE_BUTTON &&
            (F.eButton == TOUCH_BTN_ACTION || F.eButton == TOUCH_BTN_PICKUP || F.eButton == TOUCH_BTN_HOLSTER))
            continue;
        if (bKeepHoldButton && F.eRole == FINGER_ROLE_PANEL && F.bHoldTriggered)
            continue;
        if (eNew == TOUCH_MODE_DEATH && s_Touch.Context.bLastStand && F.eRole == FINGER_ROLE_LOOK)
            continue;
        F.bActive = false;
    }

    if (eNew != TOUCH_MODE_INVENTORY && eOld == TOUCH_MODE_INVENTORY) {
        s_Touch.bInventoryLatched = false;
        s_Touch.bInventorySeenOpen = false;
    }
    if (eNew != TOUCH_MODE_ACTION_LIST) {
        s_Touch.bActionListLatched = false;
        s_Touch.bPickupListLatched = false;
        s_Touch.bContainerListLatched = false;
    }
}

static void HandleButtonPress(SFingerTrack &F, ETouchButtonIdSDL eBtn)
{
    switch (eBtn) {
    case TOUCH_BTN_FIRE:
    case TOUCH_BTN_FIRE_LEFT:
        TriggerHaptic(TOUCH_HAPTIC_HEAVY);
        break;
    case TOUCH_BTN_SNEAK:
        s_Touch.bSneakToggled = !s_Touch.bSneakToggled;
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_INSTINCT:
        s_Touch.bInstinctHeldFinger = true;
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_INVENTORY:
        // Latch PAD_SQUARE held so InventoryMenuOpen (holddown >= 0.2s) opens
        // the 3D carousel and stays open until EQUIP is tapped.
        s_Touch.bInventoryLatched = true;
        s_Touch.fInventoryLatchAge = 0.0f;
        s_Touch.bInventorySeenOpen = false;
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_RELOAD:
        QueuePulse(PAD_RIGHT2);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_DROP:
        QueuePulse(PAD_TRIANGLE);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_THROW:
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_CAMERA:
        QueuePulse(PAD_RIGHTSTICK);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_ZOOM_IN:
        QueuePulse(PAD_UP);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_ZOOM_OUT:
        QueuePulse(PAD_DOWN);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MAP:
        QueuePulse(PAD_LEFT2);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_BRIEFING:
        QueuePulse(PAD_SELECT);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_PAUSE:
        QueuePulse(PAD_START);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_ACTION:
    case TOUCH_BTN_PICKUP:
    case TOUCH_BTN_HOLSTER:
        // Held directly while finger is down; short tap fires fasttap on up,
        // long hold triggers holddown list/inventory + drag-to-select!
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_INV_PREV:
        QueuePulse(PAD_LEFT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_INV_NEXT:
        QueuePulse(PAD_RIGHT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_INV_EQUIP:
        s_Touch.bInventoryLatched = false;
        s_Touch.bInventorySeenOpen = false;
        TriggerHaptic(TOUCH_HAPTIC_HEAVY);
        break;
    case TOUCH_BTN_LIST_UP:
        QueuePulse(PAD_UP);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_LIST_DOWN:
        QueuePulse(PAD_DOWN);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_LIST_CONFIRM:
        s_Touch.bActionListLatched = false;
        s_Touch.bPickupListLatched = false;
        s_Touch.bContainerListLatched = false;
        TriggerHaptic(TOUCH_HAPTIC_HEAVY);
        break;
    case TOUCH_BTN_LIST_CANCEL:
        s_Touch.bActionListLatched = false;
        s_Touch.bPickupListLatched = false;
        s_Touch.bContainerListLatched = false;
        QueuePulse(PAD_TRIANGLE);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_MAP_CLOSE:
        QueuePulse(PAD_LEFT2);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_MAP_LEGEND:
        QueuePulse(PAD_SQUARE);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_MAP_LIST:
        QueuePulse(PAD_CROSS);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_MAP_FLOOR_UP:
        QueuePulse(PAD_LEFT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MAP_FLOOR_DOWN:
        QueuePulse(PAD_RIGHT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MAP_ZOOM_IN:
    case TOUCH_BTN_MAP_ZOOM_OUT:
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MENU_UP:
        QueuePulse(PAD_UP);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MENU_DOWN:
        QueuePulse(PAD_DOWN);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MENU_LEFT:
        QueuePulse(PAD_LEFT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MENU_RIGHT:
        QueuePulse(PAD_RIGHT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MENU_SELECT:
        QueuePulse(PAD_CROSS);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_MENU_BACK:
        QueuePulse(PAD_TRIANGLE);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_MENU_L1:
        QueuePulse(PAD_LEFT1);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_MENU_R1:
        QueuePulse(PAD_RIGHT1);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_NEWS_ZOOM_IN:
        QueuePulse(PAD_UP);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_NEWS_ZOOM_OUT:
        QueuePulse(PAD_DOWN);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        break;
    case TOUCH_BTN_NEWS_CONTINUE:
        QueuePulse(PAD_CROSS);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_SKIP:
        QueuePulse(PAD_CROSS);
        QueuePulse(PAD_START);
        s_Touch.fSkipPromptTimer = 0.0f;
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    case TOUCH_BTN_CONTINUE:
        QueuePulse(PAD_START);
        TriggerHaptic(TOUCH_HAPTIC_TAP);
        break;
    default:
        break;
    }
    (void)F;
}

static void HandleButtonRelease(const SFingerTrack &F, uint64 lNowMs, bool bCanceled)
{
    const uint64 lHeldMs = lNowMs >= F.lDownMs ? lNowMs - F.lDownMs : 0;
    switch (F.eButton) {
    case TOUCH_BTN_INSTINCT:
        s_Touch.bInstinctHeldFinger = false;
        // Hybrid tap-toggle / hold: quick tap (< 220 ms) toggles Instinct;
        // longer hold turns Instinct off when lifted.
        if (!bCanceled && lHeldMs < 220)
            s_Touch.bInstinctToggled = !s_Touch.bInstinctToggled;
        else
            s_Touch.bInstinctToggled = false;
        break;
    case TOUCH_BTN_ACTION:
        // Guarantee very fast taps (< 1 frame) still register a clean fasttap edge.
        if (!bCanceled && lHeldMs < 170 && !F.bHoldTriggered)
            QueuePulse(PAD_CROSS);
        break;
    case TOUCH_BTN_PICKUP:
        if (!bCanceled && lHeldMs < 170 && !F.bHoldTriggered)
            QueuePulse(PAD_CIRCLE);
        break;
    case TOUCH_BTN_HOLSTER:
        if (!bCanceled && lHeldMs < 170 && !F.bHoldTriggered)
            QueuePulse(PAD_SQUARE);
        break;
    default:
        break;
    }
}

// Holding Square, a horizontal slide spins the 3D inventory wheel.
static void SpinInventoryWheel(SFingerTrack &F, float fDx, float u)
{
    F.fDragAccumX += fDx;
    const float fStep = 38.0f * u;
    while (F.fDragAccumX >= fStep) {
        F.fDragAccumX -= fStep;
        QueuePulse(PAD_RIGHT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
    }
    while (F.fDragAccumX <= -fStep) {
        F.fDragAccumX += fStep;
        QueuePulse(PAD_LEFT);
        TriggerHaptic(TOUCH_HAPTIC_TICK);
    }
}

static bool PanelHoldActive()
{
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        const SFingerTrack &F = s_Touch.aFingers[i];
        if (F.bActive && F.eRole == FINGER_ROLE_PANEL && F.bHoldTriggered)
            return true;
    }
    return false;
}

// Drops what a finger's role holds so it can join the three-finger gesture.
// Pulses it already queued (reload, drop, ...) still go through.
static void CancelFingerEffects(SFingerTrack &F)
{
    switch (F.eRole) {
    case FINGER_ROLE_STICK:
        ReleaseStick();
        break;
    case FINGER_ROLE_BUTTON:
        if (F.eButton == TOUCH_BTN_SNEAK) {
            s_Touch.bSneakToggled = !s_Touch.bSneakToggled;
        } else if (F.eButton == TOUCH_BTN_INSTINCT) {
            s_Touch.bInstinctHeldFinger = false;
        } else if (F.eButton == TOUCH_BTN_INVENTORY) {
            s_Touch.bInventoryLatched = false;
            s_Touch.bInventorySeenOpen = false;
        }
        break;
    case FINGER_ROLE_LOOK:
        s_Touch.fLookAccumX = 0.0f;
        s_Touch.fLookAccumY = 0.0f;
        break;
    case FINGER_ROLE_PINCH:
        s_Touch.fPinchZoomAccum = 0.0f;
        break;
    default:
        break;
    }
    F.eRole = FINGER_ROLE_GESTURE;
    F.eButton = TOUCH_BTN_NONE;
    F.bHoldTriggered = false;
}

// Reprisal pauses on three fingers: when New is the third to land within
// TOUCH_TRIPLE_WINDOW_MS, all of them stop moving, firing and looking.
static bool TryStartTripleGesture(SFingerTrack &New, uint64 lNowMs)
{
    int32 lRecent = 0;
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        const SFingerTrack &F = s_Touch.aFingers[i];
        if (F.bActive && &F != &New && lNowMs >= F.lDownMs && lNowMs - F.lDownMs <= TOUCH_TRIPLE_WINDOW_MS)
            lRecent++;
    }
    if (lRecent < 2)
        return false;
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        SFingerTrack &F = s_Touch.aFingers[i];
        if (F.bActive && &F != &New && lNowMs >= F.lDownMs && lNowMs - F.lDownMs <= TOUCH_TRIPLE_WINDOW_MS)
            CancelFingerEffects(F);
    }
    New.eRole = FINGER_ROLE_GESTURE;
    s_Touch.bTripleFired = false;
    s_Touch.lTripleStartMs = lNowMs;
    return true;
}

} // namespace

void TouchControlsSetHapticCallback(void (*fnHaptic)(int32 lStrength))
{
    s_Touch.fnHaptic = fnHaptic;
}

void TouchControlsCoreSetForceSupported(int32 lForce)
{
    s_Touch.lForceSupported = lForce;
}

bool TouchControlsCoreSupported()
{
    if (s_Touch.lForceSupported >= 0)
        return s_Touch.lForceSupported != 0;
    if (DISPLAY_FULLSCREEN_ONLY)
        return true;
    const char *pszEnv = SDL_getenv("OPENBLOOD_TOUCH_CONTROLS");
    return pszEnv && pszEnv[0] && SDL_strcmp(pszEnv, "0") != 0;
}

bool TouchControlsCoreActive(bool bDebugUiOpen)
{
    if (!TouchControlsCoreSupported() || bDebugUiOpen)
        return false;
    const int32 lMode = Settings().lTouchControls;
    if (lMode == TOUCH_CONTROLS_OFF)
        return false;
    if (lMode == TOUCH_CONTROLS_ON)
        return true;
    // TOUCH_CONTROLS_AUTO: active when no physical controller is connected
    // and no external keyboard/mouse has taken over.
    return !s_Touch.bGamepadConnected && !s_Touch.bExternalInputActive;
}

void TouchControlsCoreReset()
{
    const int32 lForce = s_Touch.lForceSupported;
    const bool bGamepad = s_Touch.bGamepadConnected;
    void (*fnHaptic)(int32) = s_Touch.fnHaptic;
    SDL_zero(s_Touch);
    s_Touch.lForceSupported = lForce;
    s_Touch.bGamepadConnected = bGamepad;
    s_Touch.fnHaptic = fnHaptic;
    for (int32 i = 0; i < TOUCH_BTN_COUNT; i++)
        s_Touch.aButtons[i].eId = static_cast<ETouchButtonIdSDL>(i);
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++)
        s_Touch.aFingers[i].eButton = TOUCH_BTN_NONE;
}

void TouchControlsCoreSetGamepadConnected(bool bConnected)
{
    if (s_Touch.bGamepadConnected == bConnected)
        return;
    s_Touch.bGamepadConnected = bConnected;
    if (bConnected && Settings().lTouchControls == TOUCH_CONTROLS_AUTO) {
        // Release every virtual finger and latch immediately on pad connect.
        s_Touch.bSneakToggled = false;
        s_Touch.bInstinctToggled = false;
        s_Touch.bInstinctHeldFinger = false;
        s_Touch.bInventoryLatched = false;
        s_Touch.bInventorySeenOpen = false;
        s_Touch.bActionListLatched = false;
        s_Touch.bPickupListLatched = false;
        s_Touch.bContainerListLatched = false;
        s_Touch.fThrowCharge = 0.0f;
        s_Touch.fLookAccumX = 0.0f;
        s_Touch.fLookAccumY = 0.0f;
        s_Touch.fLatchedLookX = 0.0f;
        s_Touch.fLatchedLookY = 0.0f;
        s_Touch.bLatchedDirectLook = false;
        ReleaseStick();
        SDL_zero(s_Touch.aFingers);
        for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++)
            s_Touch.aFingers[i].eButton = TOUCH_BTN_NONE;
        SDL_zero(s_Touch.aPulses);
    }
}

void TouchControlsCoreSetExternalInput(bool bExternal)
{
    if (s_Touch.bExternalInputActive == bExternal)
        return;
    s_Touch.bExternalInputActive = bExternal;
    if (bExternal && Settings().lTouchControls == TOUCH_CONTROLS_AUTO) {
        s_Touch.bSneakToggled = false;
        s_Touch.bInstinctToggled = false;
        s_Touch.bInstinctHeldFinger = false;
        s_Touch.bInventoryLatched = false;
        s_Touch.bInventorySeenOpen = false;
        ReleaseStick();
        SDL_zero(s_Touch.aFingers);
        for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++)
            s_Touch.aFingers[i].eButton = TOUCH_BTN_NONE;
    }
}

void TouchControlsCoreStepFrame(const STouchViewportSDL &Viewport, const STouchContextSDL &Context, float fDeltaSeconds,
    STouchMenuTapSDL *pMenuTapOut)
{
    const float fDt = Clampf(fDeltaSeconds, 0.0f, 0.1f);
    s_Touch.Viewport = Viewport;
    s_Touch.Context = Context;

    HandleModeTransition(s_Touch.ePrevMode, Context.eMode);
    s_Touch.ePrevMode = Context.eMode;

    // A weapon panel press held long enough holds Square for the inventory.
    for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
        SFingerTrack &F = s_Touch.aFingers[i];
        if (!F.bActive)
            continue;
        F.fHeldSeconds += fDt;
        if (F.eRole == FINGER_ROLE_PANEL && !F.bHoldTriggered && F.fHeldSeconds * 1000.0f >= TOUCH_PANEL_HOLD_MS) {
            F.bHoldTriggered = true;
            TriggerHaptic(TOUCH_HAPTIC_TAP);
        }
    }

    // Manage inventory latch lifecycle.
    if (s_Touch.bInventoryLatched) {
        if (Context.eMode == TOUCH_MODE_INVENTORY) {
            s_Touch.bInventorySeenOpen = true;
        } else {
            s_Touch.fInventoryLatchAge += fDt;
            // Release automatically if inventory closed or couldn't open (empty inventory).
            if (s_Touch.bInventorySeenOpen || s_Touch.fInventoryLatchAge > 0.65f) {
                s_Touch.bInventoryLatched = false;
                s_Touch.bInventorySeenOpen = false;
            }
        }
    }

    // Track container list latch so player doesn't need to keep holding Cross.
    if (Context.bContainerListOpen)
        s_Touch.bContainerListLatched = true;
    else
        s_Touch.bContainerListLatched = false;

    // Step skip-prompt fade timer.
    if (s_Touch.fSkipPromptTimer > 0.0f) {
        s_Touch.fSkipPromptTimer -= fDt;
        if (s_Touch.fSkipPromptTimer < 0.0f)
            s_Touch.fSkipPromptTimer = 0.0f;
    }

    // Step throw hold charge indicator (0..1 over 0.7s).
    if (IsButtonHeldByFinger(TOUCH_BTN_THROW))
        s_Touch.fThrowCharge = Clampf(s_Touch.fThrowCharge + fDt / 0.7f, 0.0f, 1.0f);
    else
        s_Touch.fThrowCharge = 0.0f;

    // Update layout and button press animation weights.
    ComputeLayout();
    for (int32 i = 0; i < TOUCH_BTN_COUNT; i++) {
        const bool bPressed = IsButtonHeldByFinger(static_cast<ETouchButtonIdSDL>(i));
        const float fTarget = bPressed ? 1.0f : 0.0f;
        const float fRate = bPressed ? 22.0f : 12.0f;
        const float fDiff = fTarget - s_Touch.afButtonPress[i];
        s_Touch.afButtonPress[i] = Clampf(s_Touch.afButtonPress[i] + fDiff * SDL_min(1.0f, fRate * fDt), 0.0f, 1.0f);
    }

    // Step visual tap ripples.
    for (int32 i = 0; i < TOUCH_MAX_RIPPLES; i++) {
        if (s_Touch.aRipples[i].bActive) {
            s_Touch.aRipples[i].fAge += fDt;
            if (s_Touch.aRipples[i].fAge >= 0.35f)
                s_Touch.aRipples[i].bActive = false;
        }
    }

    // Step digital pulse queue once per game frame.
    StepPulses();

    // Latch frame look / pan / zoom deltas so every ZSysInput::Update poll in
    // this game frame sees consistent values.
    const float fH = SDL_max(Viewport.fHeight, 1.0f);
    const SSettingsSDL &S = Settings();
    const bool bFirstPersonOrScope = Context.bFirstPerson || Context.bScoped || Context.bBinoculars;
    // Direct-touch look scales in screen heights: dragging 35% of screen height
    // smoothly turns ~90-120 deg in 3rd person; 1st person divides X by 2 to
    // balance ZHitman3ControlConsoleStrafe::SetTurn's 2.5x horizontal factor.
    const float fSens = Clampf(S.fTouchLookSensitivity, 0.25f, 3.0f);
    const float fLookScaleX = (bFirstPersonOrScope ? 14.0f : 28.0f) * fSens;
    const float fLookScaleY = (bFirstPersonOrScope ? 18.0f : 20.0f) * fSens;

    float fLookX = (s_Touch.fLookAccumX / fH) * fLookScaleX;
    float fLookY = (s_Touch.fLookAccumY / fH) * fLookScaleY;
    const bool stickLook = S.bTouchStickLook && Context.eMode == TOUCH_MODE_GAMEPLAY;
    STouchStickStateSDL &stick = s_Touch.LookStick;
    stick.bVisible = false;
    if (stickLook) {
        SFingerTrack *look = FindFingerByRole(FINGER_ROLE_LOOK);
        // Dragging the fire or throw button can steer the same look stick.
        for (int i = 0; !look && i < TOUCH_MAX_FINGERS; ++i) {
            SFingerTrack &finger = s_Touch.aFingers[i];
            if (finger.bActive && finger.eRole == FINGER_ROLE_BUTTON && ButtonSupportsCameraDrag(finger.eButton))
                look = &finger;
        }
        stick.bVisible = stick.bActive = look && !FindFingerByRole(FINGER_ROLE_PINCH);
        fLookX = fLookY = 0;
        if (stick.bActive) {
            stick.fOriginX = look->fStartX;
            stick.fOriginY = look->fStartY;
            stick.fRadius = s_Touch.Stick.fRadius;
            UpdateStickFromFinger(stick, look->fX, look->fY);
            fLookX = Clampf(stick.fAxisX * fSens, -1, 1);
            fLookY = Clampf(stick.fAxisY * fSens, -1, 1);
        }
    }
    if (S.bInvertTouchLookY)
        fLookY = -fLookY;
    fLookX = Clampf(fLookX, -18.0f, 18.0f);
    fLookY = Clampf(fLookY, -14.0f, 14.0f);

    s_Touch.fLatchedLookX = fLookX;
    s_Touch.fLatchedLookY = fLookY;
    s_Touch.bLatchedDirectLook = (SDL_fabsf(fLookX) > 1e-5f || SDL_fabsf(fLookY) > 1e-5f);
    s_Touch.fLookAccumX = 0.0f;
    s_Touch.fLookAccumY = 0.0f;

    // Map / newspaper pan velocity.
    s_Touch.fLatchedPanX = Clampf((s_Touch.fPanAccumX / fH) * 16.0f, -2.5f, 2.5f);
    s_Touch.fLatchedPanY = Clampf((s_Touch.fPanAccumY / fH) * 16.0f, -2.5f, 2.5f);
    s_Touch.fPanAccumX = 0.0f;
    s_Touch.fPanAccumY = 0.0f;

    // Map zoom from pinch or +/- buttons.
    float fMapZoom = Clampf((s_Touch.fPinchZoomAccum / fH) * 18.0f, -2.0f, 2.0f);
    if (IsButtonHeldByFinger(TOUCH_BTN_MAP_ZOOM_IN))
        fMapZoom = 1.0f;
    else if (IsButtonHeldByFinger(TOUCH_BTN_MAP_ZOOM_OUT))
        fMapZoom = -1.0f;
    s_Touch.fLatchedMapZoom = fMapZoom;
    if (Context.eMode == TOUCH_MODE_MAP)
        s_Touch.fPinchZoomAccum = 0.0f;

    // Deliver any pending direct menu tap.
    if (pMenuTapOut) {
        *pMenuTapOut = s_Touch.PendingMenuTap;
        s_Touch.PendingMenuTap.bPending = false;
    }
}

bool TouchControlsCoreFingerDown(SDL_FingerID FingerId, float fX, float fY, uint64 lNowMs)
{
    if (s_Touch.bExternalInputActive)
        s_Touch.bExternalInputActive = false;

    const ETouchModeSDL eMode = s_Touch.Context.eMode;
    if (eMode == TOUCH_MODE_HIDDEN)
        return false;

    if (s_Touch.fUnit <= 0.0f)
        ComputeLayout();

    SFingerTrack *pF = AllocFinger(FingerId);
    if (!pF)
        return false;
    pF->fStartX = fX;
    pF->fStartY = fY;
    pF->fX = fX;
    pF->fY = fY;
    pF->fDragAccumX = 0.0f;
    pF->fDragAccumY = 0.0f;
    pF->lDownMs = lNowMs;
    pF->fHeldSeconds = 0.0f;
    pF->bHoldTriggered = false;
    pF->bSwiped = false;

    // 0. Reprisal's three-finger pause gesture takes every finger it involves.
    if (ReprisalGameplay()) {
        if (FindFingerByRole(FINGER_ROLE_GESTURE) && pF->eRole == FINGER_ROLE_NONE) {
            pF->eRole = FINGER_ROLE_GESTURE;
            return true;
        }
        if (TryStartTripleGesture(*pF, lNowMs))
            return true;
    }

    // 1. Check overlay buttons first.
    const ETouchButtonIdSDL eHit = HitTestButton(fX, fY);
    if (eHit != TOUCH_BTN_NONE) {
        pF->eRole = FINGER_ROLE_BUTTON;
        pF->eButton = eHit;
        HandleButtonPress(*pF, eHit);
        return true;
    }

    // 2. Mode-specific open-canvas touch routing.
    switch (eMode) {
    case TOUCH_MODE_GAMEPLAY: {
        const float u = SDL_max(s_Touch.fUnit, 0.75f);
        const float fTopExclude = s_Touch.Viewport.fSafeTop + 44.0f * u;
        const bool bNoStick = !FindFingerByRole(FINGER_ROLE_STICK);
        bool bClaimStick = false;
        const float stickX = Settings().bTouchLeftHanded ? s_Touch.Viewport.fWidth - fX : fX;
        // Reprisal's weapon panel: a tap holsters, a long press opens the inventory.
        if (s_Touch.Context.bReprisalLayout && !s_Touch.Context.bKeyhole && !s_Touch.Context.bInCloset && InWeaponPanel(fX, fY)) {
            pF->eRole = FINGER_ROLE_PANEL;
            return true;
        }
        if (bNoStick && s_Touch.Stick.bVisible && stickX < s_Touch.Viewport.fWidth * 0.45f && fY > fTopExclude) {
            if (Settings().bTouchFloatingStick) {
                bClaimStick = true;
            } else {
                const float fDx = fX - s_Touch.Stick.fHomeX;
                const float fDy = fY - s_Touch.Stick.fHomeY;
                const float fMaxR = s_Touch.Stick.fRadius * 1.45f;
                bClaimStick = (fDx * fDx + fDy * fDy) <= fMaxR * fMaxR;
            }
        }
        if (bClaimStick) {
            pF->eRole = FINGER_ROLE_STICK;
            s_Touch.Stick.bActive = true;
            if (Settings().bTouchFloatingStick) {
                const float fR = s_Touch.Stick.fRadius;
                const float fMinX = SDL_max(s_Touch.Viewport.fSafeLeft, 10.0f * u) + fR * 0.65f;
                const float fMaxX = SDL_max(fMinX, s_Touch.Viewport.fWidth * 0.42f);
                const float fMinY = fTopExclude + fR * 0.65f;
                const float fMaxY = SDL_max(fMinY, s_Touch.Viewport.fHeight - SDL_max(s_Touch.Viewport.fSafeBottom, 10.0f * u) - fR * 0.65f);
                s_Touch.Stick.fOriginX = Settings().bTouchLeftHanded ? Clampf(fX, s_Touch.Viewport.fWidth - fMaxX, s_Touch.Viewport.fWidth - SDL_max(s_Touch.Viewport.fSafeRight, 10.0f * u) - fR * 0.65f) : Clampf(fX, fMinX, fMaxX);
                s_Touch.Stick.fOriginY = Clampf(fY, fMinY, fMaxY);
            } else {
                s_Touch.Stick.fOriginX = s_Touch.Stick.fHomeX;
                s_Touch.Stick.fOriginY = s_Touch.Stick.fHomeY;
            }
            UpdateStickFromFinger(s_Touch.Stick, fX, fY);
            return true;
        }
        if (ModeAllowsPinch(eMode) && FindFingerByRole(FINGER_ROLE_LOOK) && !FindFingerByRole(FINGER_ROLE_PINCH)) {
            SFingerTrack *pLook = FindFingerByRole(FINGER_ROLE_LOOK);
            pF->eRole = FINGER_ROLE_PINCH;
            s_Touch.fPinchLastDist = Hypotf(fX - pLook->fX, fY - pLook->fY);
            return true;
        }
        pF->eRole = FINGER_ROLE_LOOK;
        return true;
    }

    case TOUCH_MODE_INVENTORY:
        pF->eRole = FINGER_ROLE_INV_SWIPE;
        return true;

    case TOUCH_MODE_ACTION_LIST:
        // Allow vertical swipe anywhere to browse the list.
        pF->eRole = FINGER_ROLE_INV_SWIPE;
        return true;

    case TOUCH_MODE_MAP:
    case TOUCH_MODE_NEWSPAPER:
        if (!FindFingerByRole(FINGER_ROLE_LOOK)) {
            pF->eRole = FINGER_ROLE_LOOK;
            return true;
        }
        if (!FindFingerByRole(FINGER_ROLE_PINCH)) {
            SFingerTrack *pPan = FindFingerByRole(FINGER_ROLE_LOOK);
            pF->eRole = FINGER_ROLE_PINCH;
            s_Touch.fPinchLastDist = Hypotf(fX - pPan->fX, fY - pPan->fY);
            return true;
        }
        return true;

    case TOUCH_MODE_MENU:
        pF->eRole = FINGER_ROLE_MENU_TOUCH;
        if (!s_Touch.Context.bTitleScreen) {
            s_Touch.PendingMenuTap.bPending = true;
            s_Touch.PendingMenuTap.bFocusOnly = true;
            s_Touch.PendingMenuTap.fWindowX = fX;
            s_Touch.PendingMenuTap.fWindowY = fY;
        }
        SpawnRipple(fX, fY);
        return true;

    case TOUCH_MODE_MOVIE:
        pF->eRole = FINGER_ROLE_MOVIE_TAP;
        s_Touch.fSkipPromptTimer = 3.5f;
        TriggerHaptic(TOUCH_HAPTIC_TICK);
        return true;

    case TOUCH_MODE_DEATH:
        if (s_Touch.Context.bLastStand) {
            pF->eRole = FINGER_ROLE_LOOK;
            return true;
        }
        pF->eRole = FINGER_ROLE_MOVIE_TAP;
        return true;

    default:
        pF->bActive = false;
        return false;
    }
}

bool TouchControlsCoreFingerMotion(SDL_FingerID FingerId, float fX, float fY, float fDx, float fDy, uint64 lNowMs)
{
    SFingerTrack *pF = FindFinger(FingerId);
    if (!pF)
        return false;
    pF->fX = fX;
    pF->fY = fY;

    const float u = SDL_max(s_Touch.fUnit, 0.75f);
    const ETouchModeSDL eMode = s_Touch.Context.eMode;

    switch (pF->eRole) {
    case FINGER_ROLE_STICK:
        UpdateStickFromFinger(s_Touch.Stick, fX, fY);
        return true;

    case FINGER_ROLE_LOOK: {
        // If a pinch partner is active, update pinch zoom instead of single-finger pan/look.
        if (SFingerTrack *pPinch = FindFingerByRole(FINGER_ROLE_PINCH)) {
            const float fDist = Hypotf(pPinch->fX - fX, pPinch->fY - fY);
            const float fDelta = fDist - s_Touch.fPinchLastDist;
            s_Touch.fPinchLastDist = fDist;
            if (eMode == TOUCH_MODE_MAP) {
                s_Touch.fPinchZoomAccum += fDelta;
            } else {
                s_Touch.fPinchZoomAccum += fDelta;
                const float fStep = 28.0f * u;
                while (s_Touch.fPinchZoomAccum >= fStep) {
                    s_Touch.fPinchZoomAccum -= fStep;
                    QueuePulse(PAD_UP);
                    TriggerHaptic(TOUCH_HAPTIC_TICK);
                }
                while (s_Touch.fPinchZoomAccum <= -fStep) {
                    s_Touch.fPinchZoomAccum += fStep;
                    QueuePulse(PAD_DOWN);
                    TriggerHaptic(TOUCH_HAPTIC_TICK);
                }
            }
            return true;
        }
        if (eMode == TOUCH_MODE_MAP || eMode == TOUCH_MODE_NEWSPAPER) {
            s_Touch.fPanAccumX -= fDx;
            s_Touch.fPanAccumY -= fDy;
        } else {
            s_Touch.fLookAccumX += fDx;
            s_Touch.fLookAccumY += fDy;
        }
        return true;
    }

    case FINGER_ROLE_PINCH: {
        if (SFingerTrack *pLook = FindFingerByRole(FINGER_ROLE_LOOK)) {
            const float fDist = Hypotf(fX - pLook->fX, fY - pLook->fY);
            const float fDelta = fDist - s_Touch.fPinchLastDist;
            s_Touch.fPinchLastDist = fDist;
            if (eMode == TOUCH_MODE_MAP) {
                s_Touch.fPinchZoomAccum += fDelta;
            } else {
                s_Touch.fPinchZoomAccum += fDelta;
                const float fStep = 28.0f * u;
                while (s_Touch.fPinchZoomAccum >= fStep) {
                    s_Touch.fPinchZoomAccum -= fStep;
                    QueuePulse(PAD_UP);
                    TriggerHaptic(TOUCH_HAPTIC_TICK);
                }
                while (s_Touch.fPinchZoomAccum <= -fStep) {
                    s_Touch.fPinchZoomAccum += fStep;
                    QueuePulse(PAD_DOWN);
                    TriggerHaptic(TOUCH_HAPTIC_TICK);
                }
            }
        }
        return true;
    }

    case FINGER_ROLE_BUTTON: {
        const uint64 lHeldMs = lNowMs >= pF->lDownMs ? lNowMs - pF->lDownMs : 0;
        if (ButtonSupportsCameraDrag(pF->eButton) && (eMode == TOUCH_MODE_GAMEPLAY || (eMode == TOUCH_MODE_DEATH && s_Touch.Context.bLastStand))) {
            // Simultaneous fire-and-aim / throw-and-aim drag!
            s_Touch.fLookAccumX += fDx;
            s_Touch.fLookAccumY += fDy;
        } else if ((pF->eButton == TOUCH_BTN_ACTION || pF->eButton == TOUCH_BTN_PICKUP) &&
            (lHeldMs >= 200 || s_Touch.Context.bActionListOpen || s_Touch.Context.bPickupListOpen)) {
            // Hold Action/Pickup + slide thumb vertically to choose from list!
            pF->bHoldTriggered = true;
            pF->fDragAccumY += fDy;
            const float fStep = 28.0f * u;
            while (pF->fDragAccumY >= fStep) {
                pF->fDragAccumY -= fStep;
                QueuePulse(PAD_DOWN);
                TriggerHaptic(TOUCH_HAPTIC_TICK);
            }
            while (pF->fDragAccumY <= -fStep) {
                pF->fDragAccumY += fStep;
                QueuePulse(PAD_UP);
                TriggerHaptic(TOUCH_HAPTIC_TICK);
            }
        } else if (pF->eButton == TOUCH_BTN_HOLSTER && (lHeldMs >= 200 || eMode == TOUCH_MODE_INVENTORY)) {
            // Hold Holster + slide thumb horizontally to spin the 3D inventory wheel!
            pF->bHoldTriggered = true;
            SpinInventoryWheel(*pF, fDx, u);
        }
        return true;
    }

    case FINGER_ROLE_PANEL: {
        const uint64 lHeldMs = lNowMs >= pF->lDownMs ? lNowMs - pF->lDownMs : 0;
        if (!pF->bHoldTriggered && lHeldMs >= TOUCH_PANEL_HOLD_MS) {
            pF->bHoldTriggered = true;
            TriggerHaptic(TOUCH_HAPTIC_TAP);
        }
        if (pF->bHoldTriggered)
            SpinInventoryWheel(*pF, fDx, u);
        return true;
    }

    case FINGER_ROLE_GESTURE: {
        // Swiping the three fingers up or down pauses at once.
        float fMoveY = 0.0f;
        int32 lCount = 0;
        for (int32 i = 0; i < TOUCH_MAX_FINGERS; i++) {
            const SFingerTrack &F = s_Touch.aFingers[i];
            if (F.bActive && F.eRole == FINGER_ROLE_GESTURE) {
                fMoveY += F.fY - F.fStartY;
                lCount++;
            }
        }
        if (!s_Touch.bTripleFired && lCount > 0 &&
            SDL_fabsf(fMoveY / static_cast<float>(lCount)) > TOUCH_TRIPLE_SWIPE * s_Touch.Viewport.fHeight) {
            s_Touch.bTripleFired = true;
            QueuePulse(PAD_START);
            TriggerHaptic(TOUCH_HAPTIC_TAP);
        }
        return true;
    }

    case FINGER_ROLE_INV_SWIPE: {
        if (eMode == TOUCH_MODE_INVENTORY) {
            pF->fDragAccumX += fDx;
            const float fStep = 40.0f * u;
            while (pF->fDragAccumX >= fStep) {
                pF->fDragAccumX -= fStep;
                pF->bSwiped = true;
                QueuePulse(PAD_RIGHT);
                TriggerHaptic(TOUCH_HAPTIC_TICK);
            }
            while (pF->fDragAccumX <= -fStep) {
                pF->fDragAccumX += fStep;
                pF->bSwiped = true;
                QueuePulse(PAD_LEFT);
                TriggerHaptic(TOUCH_HAPTIC_TICK);
            }
        } else if (eMode == TOUCH_MODE_ACTION_LIST) {
            pF->fDragAccumY += fDy;
            const float fStep = 28.0f * u;
            while (pF->fDragAccumY >= fStep) {
                pF->fDragAccumY -= fStep;
                pF->bSwiped = true;
                QueuePulse(PAD_DOWN);
                TriggerHaptic(TOUCH_HAPTIC_TICK);
            }
            while (pF->fDragAccumY <= -fStep) {
                pF->fDragAccumY += fStep;
                pF->bSwiped = true;
                QueuePulse(PAD_UP);
                TriggerHaptic(TOUCH_HAPTIC_TICK);
            }
        }
        return true;
    }

    case FINGER_ROLE_MENU_TOUCH: {
        pF->fDragAccumX += fDx;
        pF->fDragAccumY += fDy;
        const float fStep = 34.0f * u;
        if (SDL_fabsf(pF->fDragAccumX) >= fStep && SDL_fabsf(pF->fDragAccumX) >= SDL_fabsf(pF->fDragAccumY)) {
            QueuePulse(pF->fDragAccumX > 0.0f ? PAD_RIGHT : PAD_LEFT);
            pF->fDragAccumX = 0.0f;
            pF->bSwiped = true;
            TriggerHaptic(TOUCH_HAPTIC_TICK);
        } else if (SDL_fabsf(pF->fDragAccumY) >= fStep) {
            QueuePulse(pF->fDragAccumY > 0.0f ? PAD_DOWN : PAD_UP);
            pF->fDragAccumY = 0.0f;
            pF->bSwiped = true;
            TriggerHaptic(TOUCH_HAPTIC_TICK);
        }
        return true;
    }

    default:
        return true;
    }
}

bool TouchControlsCoreFingerUp(SDL_FingerID FingerId, float fX, float fY, bool bCanceled, uint64 lNowMs)
{
    SFingerTrack *pF = FindFinger(FingerId);
    if (!pF)
        return false;
    pF->fX = fX;
    pF->fY = fY;

    const float u = SDL_max(s_Touch.fUnit, 0.75f);
    const uint64 lHeldMs = lNowMs >= pF->lDownMs ? lNowMs - pF->lDownMs : 0;
    switch (pF->eRole) {
    case FINGER_ROLE_STICK:
        ReleaseStick();
        break;
    case FINGER_ROLE_BUTTON:
        HandleButtonRelease(*pF, lNowMs, bCanceled);
        break;
    case FINGER_ROLE_LOOK: {
        // Reprisal: a quick tap on the look side performs the highlighted
        // action, or else picks up.
        const STouchViewportSDL &V = s_Touch.Viewport;
        const float fSideX = Settings().bTouchLeftHanded ? V.fWidth - pF->fStartX : pF->fStartX;
        if (!bCanceled && ReprisalGameplay() && lHeldMs < TOUCH_TAP_MAX_MS && fSideX >= V.fWidth * 0.45f &&
            Hypotf(fX - pF->fStartX, fY - pF->fStartY) < TOUCH_TAP_SLOP * V.fHeight && !FindFingerByRole(FINGER_ROLE_PINCH)) {
            if (s_Touch.Context.bHasAction) {
                QueuePulse(PAD_CROSS);
                TriggerHaptic(TOUCH_HAPTIC_TAP);
            } else if (s_Touch.Context.bHasPickup) {
                QueuePulse(PAD_CIRCLE);
                TriggerHaptic(TOUCH_HAPTIC_TAP);
            }
        }
        break;
    }
    case FINGER_ROLE_PANEL:
        if (!bCanceled && !pF->bHoldTriggered) {
            QueuePulse(PAD_SQUARE);
            TriggerHaptic(TOUCH_HAPTIC_TAP);
        }
        break;
    case FINGER_ROLE_GESTURE: {
        // Three fingers tapped together also pause.
        bool bOthers = false;
        for (int32 i = 0; i < TOUCH_MAX_FINGERS && !bOthers; i++) {
            const SFingerTrack &F = s_Touch.aFingers[i];
            bOthers = F.bActive && &F != pF && F.eRole == FINGER_ROLE_GESTURE;
        }
        if (!bOthers) {
            if (!bCanceled && !s_Touch.bTripleFired && lNowMs >= s_Touch.lTripleStartMs &&
                lNowMs - s_Touch.lTripleStartMs <= TOUCH_TRIPLE_TAP_MAX_MS) {
                QueuePulse(PAD_START);
                TriggerHaptic(TOUCH_HAPTIC_TAP);
            }
            s_Touch.bTripleFired = false;
        }
        break;
    }
    case FINGER_ROLE_MENU_TOUCH:
        if (!bCanceled && !pF->bSwiped) {
            const float fMove = Hypotf(fX - pF->fStartX, fY - pF->fStartY);
            if (fMove <= 22.0f * u) {
                if (s_Touch.Context.bTitleScreen) {
                    QueuePulse(PAD_CROSS);
                } else {
                    s_Touch.PendingMenuTap.bPending = true;
                    s_Touch.PendingMenuTap.bFocusOnly = false;
                    s_Touch.PendingMenuTap.fWindowX = fX;
                    s_Touch.PendingMenuTap.fWindowY = fY;
                }
                TriggerHaptic(TOUCH_HAPTIC_TAP);
            }
        }
        break;
    case FINGER_ROLE_PINCH:
        s_Touch.fPinchZoomAccum = 0.0f;
        break;
    default:
        break;
    }

    pF->bActive = false;
    pF->eRole = FINGER_ROLE_NONE;
    pF->eButton = TOUCH_BTN_NONE;
    return true;
}

void TouchControlsCoreBackButton()
{
    switch (s_Touch.Context.eMode) {
    case TOUCH_MODE_GAMEPLAY:
        QueuePulse(PAD_START);
        break;
    case TOUCH_MODE_INVENTORY:
        s_Touch.bInventoryLatched = false;
        s_Touch.bInventorySeenOpen = false;
        break;
    case TOUCH_MODE_MAP:
        QueuePulse(PAD_LEFT2);
        break;
    case TOUCH_MODE_MENU:
        QueuePulse(PAD_TRIANGLE);
        break;
    case TOUCH_MODE_NEWSPAPER:
        QueuePulse(PAD_CROSS);
        break;
    case TOUCH_MODE_MOVIE:
        if (s_Touch.fSkipPromptTimer > 0.0f) {
            QueuePulse(PAD_CROSS);
            QueuePulse(PAD_START);
            s_Touch.fSkipPromptTimer = 0.0f;
        } else {
            s_Touch.fSkipPromptTimer = 3.5f;
        }
        break;
    case TOUCH_MODE_DEATH:
        QueuePulse(PAD_START);
        break;
    default:
        break;
    }
}

void TouchControlsCoreSample(bool *pbButtons, float *pfAxes, bool *pbDirectLook, bool *pbInstinctHeld)
{
    if (pbDirectLook)
        *pbDirectLook = false;
    if (pbInstinctHeld)
        *pbInstinctHeld = false;

    const ETouchModeSDL eMode = s_Touch.Context.eMode;
    if (eMode == TOUCH_MODE_HIDDEN)
        return;

    // 1. Active pulses.
    for (int32 i = 0; i < PAD_BUTTON_COUNT; i++) {
        if (s_Touch.aPulses[i].lHoldFrames > 0)
            pbButtons[i] = true;
    }

    // 2. Continuously held buttons & toggles.
    if (IsButtonHeldByFinger(TOUCH_BTN_FIRE) || IsButtonHeldByFinger(TOUCH_BTN_FIRE_LEFT))
        pbButtons[PAD_RIGHT1] = true;
    if (IsButtonHeldByFinger(TOUCH_BTN_ACTION) || s_Touch.bActionListLatched || s_Touch.bContainerListLatched)
        pbButtons[PAD_CROSS] = true;
    if (IsButtonHeldByFinger(TOUCH_BTN_PICKUP) || s_Touch.bPickupListLatched)
        pbButtons[PAD_CIRCLE] = true;
    if (IsButtonHeldByFinger(TOUCH_BTN_HOLSTER) || s_Touch.bInventoryLatched || PanelHoldActive())
        pbButtons[PAD_SQUARE] = true;
    if (IsButtonHeldByFinger(TOUCH_BTN_THROW))
        pbButtons[PAD_LEFTSTICK] = true;
    if (eMode == TOUCH_MODE_GAMEPLAY && s_Touch.bSneakToggled)
        pbButtons[PAD_LEFT1] = true;

    // 3. Left movement thumbstick (gameplay).
    if (eMode == TOUCH_MODE_GAMEPLAY && s_Touch.Stick.bActive) {
        if (SDL_fabsf(s_Touch.Stick.fAxisX) > SDL_fabsf(pfAxes[PAD_LEFTX]))
            pfAxes[PAD_LEFTX] = s_Touch.Stick.fAxisX;
        if (SDL_fabsf(s_Touch.Stick.fAxisY) > SDL_fabsf(pfAxes[PAD_LEFTY]))
            pfAxes[PAD_LEFTY] = s_Touch.Stick.fAxisY;
    }

    // 4. Direct-touch camera look (gameplay & last-stand).
    if ((eMode == TOUCH_MODE_GAMEPLAY || (eMode == TOUCH_MODE_DEATH && s_Touch.Context.bLastStand)) &&
        s_Touch.bLatchedDirectLook) {
        if (SDL_fabsf(s_Touch.fLatchedLookX) > SDL_fabsf(pfAxes[PAD_RIGHTX]))
            pfAxes[PAD_RIGHTX] = s_Touch.fLatchedLookX;
        if (SDL_fabsf(s_Touch.fLatchedLookY) > SDL_fabsf(pfAxes[PAD_RIGHTY]))
            pfAxes[PAD_RIGHTY] = s_Touch.fLatchedLookY;
        if (pbDirectLook)
            *pbDirectLook = !(Settings().bTouchStickLook && eMode == TOUCH_MODE_GAMEPLAY);
    }

    // 5. Map & newspaper pan/zoom axes.
    if (eMode == TOUCH_MODE_MAP) {
        if (SDL_fabsf(s_Touch.fLatchedPanX) > SDL_fabsf(pfAxes[PAD_RIGHTX]))
            pfAxes[PAD_RIGHTX] = s_Touch.fLatchedPanX;
        if (SDL_fabsf(s_Touch.fLatchedPanY) > SDL_fabsf(pfAxes[PAD_RIGHTY]))
            pfAxes[PAD_RIGHTY] = s_Touch.fLatchedPanY;
        if (SDL_fabsf(s_Touch.fLatchedMapZoom) > SDL_fabsf(pfAxes[PAD_LEFTY]))
            pfAxes[PAD_LEFTY] = s_Touch.fLatchedMapZoom;
    } else if (eMode == TOUCH_MODE_NEWSPAPER) {
        if (SDL_fabsf(s_Touch.fLatchedPanX) > SDL_fabsf(pfAxes[PAD_RIGHTX]))
            pfAxes[PAD_RIGHTX] = s_Touch.fLatchedPanX;
        if (SDL_fabsf(s_Touch.fLatchedPanY) > SDL_fabsf(pfAxes[PAD_RIGHTY]))
            pfAxes[PAD_RIGHTY] = s_Touch.fLatchedPanY;
    }

    // 6. Instinct mod binding.
    if (pbInstinctHeld && eMode == TOUCH_MODE_GAMEPLAY && (s_Touch.bInstinctToggled || s_Touch.bInstinctHeldFinger))
        *pbInstinctHeld = true;
}

void TouchControlsCoreGetSnapshot(STouchRenderSnapshotSDL *pSnapshot)
{
    if (!pSnapshot)
        return;
    pSnapshot->eMode = s_Touch.Context.eMode;
    pSnapshot->Viewport = s_Touch.Viewport;
    pSnapshot->Context = s_Touch.Context;
    pSnapshot->Stick = s_Touch.Stick;
    pSnapshot->LookStick = s_Touch.LookStick;
    SDL_memcpy(pSnapshot->aButtons, s_Touch.aButtons, sizeof(pSnapshot->aButtons));
    SDL_memcpy(pSnapshot->afButtonPress, s_Touch.afButtonPress, sizeof(pSnapshot->afButtonPress));
    pSnapshot->fThrowCharge = s_Touch.fThrowCharge;
    pSnapshot->fSkipPromptAlpha = Clampf(s_Touch.fSkipPromptTimer * 2.0f, 0.0f, 1.0f);
    pSnapshot->bInventoryLatched = s_Touch.bInventoryLatched;
    pSnapshot->bSneakToggled = s_Touch.bSneakToggled;
    pSnapshot->bInstinctActive = s_Touch.bInstinctToggled || s_Touch.bInstinctHeldFinger;
    SDL_memcpy(pSnapshot->aRipples, s_Touch.aRipples, sizeof(pSnapshot->aRipples));
}
