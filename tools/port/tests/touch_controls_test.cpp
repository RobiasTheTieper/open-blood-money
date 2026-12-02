// Unit tests for the mobile touch screen controls state machine, adaptive
// layout, safe-area clamping, multi-touch gesture routing, and automatic
// controller handoff (touchcontrolscore.cpp).

#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <string.h>

bool ModPackageNormalizePath(const char *pszIn, char *pszOut, size_t lOutSize) {
    if (!pszIn || !pszOut || lOutSize == 0)
        return false;
    SDL_strlcpy(pszOut, pszIn, lOutSize);
    return true;
}

static int32 s_lChecks = 0;
static int32 s_lFailures = 0;
static int32 s_lHapticCalls = 0;
static int32 s_lLastHapticStrength = -1;

#define CHECK(expr) \
    do { \
        s_lChecks++; \
        if (!(expr)) { \
            s_lFailures++; \
            SDL_Log("FAIL %s:%d: %s", __FILE__, __LINE__, #expr); \
        } \
    } while (0)

static void TestHapticCallback(int32 lStrength) {
    s_lHapticCalls++;
    s_lLastHapticStrength = lStrength;
}

static STouchViewportSDL PhoneViewport() {
    // iPhone landscape dimensions with Dynamic Island & home indicator safe area.
    STouchViewportSDL V;
    V.fWidth = 852.0f;
    V.fHeight = 393.0f;
    V.fSafeLeft = 59.0f;
    V.fSafeRight = 59.0f;
    V.fSafeTop = 0.0f;
    V.fSafeBottom = 21.0f;
    return V;
}

static STouchContextSDL GameplayContext() {
    STouchContextSDL C;
    SDL_zero(C);
    C.eMode = TOUCH_MODE_GAMEPLAY;
    C.bFirstPersonAllowed = true;
    C.bHasWeapon = true;
    C.bHasFirearm = true;
    C.bHasItem = true;
    C.bCanThrow = true;
    C.bHasDrop = true;
    C.bHasAction = true;
    C.bMultiAction = true;
    C.bHasPickup = true;
    C.bHasInstinct = true;
    SDL_strlcpy(C.szActionLabel, "OPEN DOOR", sizeof(C.szActionLabel));
    SDL_strlcpy(C.szPickupLabel, "KEYCARD", sizeof(C.szPickupLabel));
    return C;
}

static void SampleFrame(const STouchViewportSDL &V, const STouchContextSDL &C, bool *abButtons, float *afAxes,
    bool *pbDirectLook = 0, bool *pbInstinct = 0, STouchMenuTapSDL *pMenuTap = 0, float fDt = 1.0f / 60.0f) {
    TouchControlsCoreStepFrame(V, C, fDt, pMenuTap);
    memset(abButtons, 0, sizeof(bool) * PAD_BUTTON_COUNT);
    memset(afAxes, 0, sizeof(float) * PAD_AXIS_COUNT);
    TouchControlsCoreSample(abButtons, afAxes, pbDirectLook, pbInstinct);
}

static void TestControllerAutoHandoff() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);
    TouchControlsCoreSetExternalInput(false);

    // Default AUTO mode: active when no controller is connected.
    CHECK(Settings().lTouchControls == TOUCH_CONTROLS_AUTO);
    CHECK(TouchControlsCoreActive(false));
    CHECK(!TouchControlsCoreActive(true)); // Hidden when Debug UI is open.

    // Connecting a controller hides touch controls immediately in AUTO mode.
    TouchControlsCoreSetGamepadConnected(true);
    CHECK(!TouchControlsCoreActive(false));

    // Forced ON overrides controller presence; forced OFF always hides.
    Settings().lTouchControls = TOUCH_CONTROLS_ON;
    CHECK(TouchControlsCoreActive(false));
    Settings().lTouchControls = TOUCH_CONTROLS_OFF;
    CHECK(!TouchControlsCoreActive(false));

    // Disconnecting controller brings touch controls back in AUTO mode.
    Settings().lTouchControls = TOUCH_CONTROLS_AUTO;
    TouchControlsCoreSetGamepadConnected(false);
    CHECK(TouchControlsCoreActive(false));

    // External KBM hides touch in AUTO; touching the screen wakes it back up.
    TouchControlsCoreSetExternalInput(true);
    CHECK(!TouchControlsCoreActive(false));
    const STouchViewportSDL V = PhoneViewport();
    const STouchContextSDL C = GameplayContext();
    TouchControlsCoreStepFrame(V, C, 1.0f / 60.0f, 0);
    TouchControlsCoreFingerDown(1, 500.0f, 200.0f, 100);
    CHECK(TouchControlsCoreActive(false));
    TouchControlsCoreFingerUp(1, 500.0f, 200.0f, false, 150);
}

static void TestSafeAreaAndLayout() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);

    const STouchViewportSDL V = PhoneViewport();
    const STouchContextSDL C = GameplayContext();
    TouchControlsCoreStepFrame(V, C, 1.0f / 60.0f, 0);

    STouchRenderSnapshotSDL Snap;
    TouchControlsCoreGetSnapshot(&Snap);
    CHECK(Snap.Stick.bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_FIRE].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_ACTION].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_PICKUP].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_RELOAD].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_HOLSTER].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_INVENTORY].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_DROP].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_THROW].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_SNEAK].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_INSTINCT].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_PAUSE].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_MAP].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_BRIEFING].bVisible);
    CHECK(Snap.aButtons[TOUCH_BTN_CAMERA].bVisible);

    // Every visible button must stay cleanly inside the safe area!
    for (int32 i = 0; i < TOUCH_BTN_COUNT; i++) {
        const STouchButtonRectSDL &B = Snap.aButtons[i];
        if (!B.bVisible)
            continue;
        if (B.bCircle) {
            CHECK(B.fX - B.fW >= V.fSafeLeft);
            CHECK(B.fX + B.fW <= V.fWidth - V.fSafeRight);
            CHECK(B.fY - B.fW >= V.fSafeTop);
            CHECK(B.fY + B.fW <= V.fHeight - V.fSafeBottom);
        } else {
            CHECK(B.fX >= V.fSafeLeft);
            CHECK(B.fX + B.fW <= V.fWidth - V.fSafeRight);
            CHECK(B.fY >= V.fSafeTop);
            CHECK(B.fY + B.fH <= V.fHeight - V.fSafeBottom);
        }
    }
}

static void TestMirroredLayoutAndLookStick() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);
    const STouchViewportSDL view = PhoneViewport();
    const STouchContextSDL context = GameplayContext();
    bool buttons[PAD_BUTTON_COUNT];
    float axes[PAD_AXIS_COUNT];
    bool direct;
    STouchRenderSnapshotSDL layout;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreGetSnapshot(&layout);
    float originalY = layout.aButtons[TOUCH_BTN_FIRE].fY;
    Settings().bTouchLeftHanded = true;
    Settings().bTouchStickLook = true;
    Settings().touchOffset[TOUCH_BTN_FIRE][1] = -0.08f;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreGetSnapshot(&layout);
    CHECK(layout.Stick.fHomeX > view.fWidth / 2);
    auto fire = layout.aButtons[TOUCH_BTN_FIRE];
    CHECK(fire.fX < view.fWidth / 2 && fire.fY < originalY);
    TouchControlsCoreFingerDown(1, fire.fX, fire.fY, 100);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_RIGHT1]);
    TouchControlsCoreFingerUp(1, fire.fX, fire.fY, false, 120);
    TouchControlsCoreFingerDown(2, 310, 145, 140);
    TouchControlsCoreFingerMotion(2, 345, 145, 35, 0, 156);
    SampleFrame(view, context, buttons, axes, &direct);
    CHECK(axes[PAD_RIGHTX] > 0.3f && !direct);
    SampleFrame(view, context, buttons, axes, &direct);
    CHECK(axes[PAD_RIGHTX] > 0.3f && !direct);
    TouchControlsCoreFingerUp(2, 345, 145, false, 180);
    SampleFrame(view, context, buttons, axes);
    CHECK(axes[PAD_RIGHTX] == 0);
}

static void TestReprisalLayout() {
    SettingsResetAll();
    TouchControlsCoreReset();
    const STouchViewportSDL view = PhoneViewport();
    STouchContextSDL context = GameplayContext();
    context.bReprisalLayout = true;
    STouchRenderSnapshotSDL layout;
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    const auto &fire = layout.aButtons[TOUCH_BTN_FIRE];
    CHECK(fire.bVisible && fire.fX > view.fWidth * 0.75f);
    CHECK(fire.fY > view.fHeight * 0.40f && fire.fY < view.fHeight * 0.55f);
    // No firearm throw in Reprisal; a throwable item without a gun keeps it.
    CHECK(!layout.aButtons[TOUCH_BTN_THROW].bVisible);
    STouchContextSDL coin = context;
    coin.bHasFirearm = false;
    TouchControlsCoreStepFrame(view, coin, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    CHECK(layout.aButtons[TOUCH_BTN_THROW].bVisible);
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    STouchViewportSDL wider = view;
    wider.fWidth += 160;
    const float fireDistanceFromEdge = view.fWidth - fire.fX;
    TouchControlsCoreStepFrame(wider, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    CHECK(SDL_fabsf(wider.fWidth - fire.fX - fireDistanceFromEdge) < 0.1f);
    Settings().touchHidden[TOUCH_BTN_FIRE] = true;
    Settings().touchHidden[TOUCH_BTN_PAUSE] = true;
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    CHECK(!fire.bVisible && layout.aButtons[TOUCH_BTN_PAUSE].bVisible);
    context.bReprisalLayout = false;
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    CHECK(fire.bVisible);
}

static STouchContextSDL ReprisalContext() {
    STouchContextSDL context = GameplayContext();
    context.bReprisalLayout = true;
    return context;
}

static bool NearPoint(const STouchButtonRectSDL &button, float x, float y) {
    return SDL_fabsf(button.fX - x) < 0.5f && SDL_fabsf(button.fY - y) < 0.5f;
}

static void TestReprisalContextualButtons() {
    SettingsResetAll();
    TouchControlsCoreReset();
    const STouchViewportSDL view = PhoneViewport();
    const float w = view.fWidth;
    const float h = view.fHeight;
    STouchContextSDL context = ReprisalContext();
    bool buttons[PAD_BUTTON_COUNT];
    float axes[PAD_AXIS_COUNT];
    STouchRenderSnapshotSDL layout;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreGetSnapshot(&layout);

    // The contextual action takes the left column's top slot; drop sits beside
    // it, pick up beside the aim button, and holster at the bottom right.
    CHECK(layout.aButtons[TOUCH_BTN_ACTION].bVisible && NearPoint(layout.aButtons[TOUCH_BTN_ACTION], .32f * h, .34f * h));
    CHECK(layout.aButtons[TOUCH_BTN_DROP].bVisible && NearPoint(layout.aButtons[TOUCH_BTN_DROP], .48f * h, .436f * h));
    CHECK(layout.aButtons[TOUCH_BTN_PICKUP].bVisible && NearPoint(layout.aButtons[TOUCH_BTN_PICKUP], w - .593f * h, .444f * h));
    CHECK(layout.aButtons[TOUCH_BTN_HOLSTER].bVisible && NearPoint(layout.aButtons[TOUCH_BTN_HOLSTER], w - .217f * h, .872f * h));
    CHECK(!layout.aButtons[TOUCH_BTN_INVENTORY].bVisible);

    // Holding the action button holds Cross.
    const STouchButtonRectSDL action = layout.aButtons[TOUCH_BTN_ACTION];
    TouchControlsCoreFingerDown(1, action.fX, action.fY, 1000);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_CROSS]);
    TouchControlsCoreFingerUp(1, action.fX, action.fY, true, 1400);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_CROSS]);

    // With nothing to do the action button is gone, and nothing invisible is
    // left mid-screen: a finger there looks around instead of holding Cross.
    context.bHasAction = false;
    context.bHasPickup = false;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreGetSnapshot(&layout);
    CHECK(!layout.aButtons[TOUCH_BTN_ACTION].bVisible);
    for (int i = 0; i < TOUCH_BTN_COUNT; i++) {
        const STouchButtonRectSDL &button = layout.aButtons[i];
        CHECK(!button.bVisible || button.fAlpha > 0.01f);
    }
    const float midX = w - .50f * h;
    const float midY = .61f * h;
    TouchControlsCoreFingerDown(2, midX, midY, 2000);
    TouchControlsCoreFingerMotion(2, midX + 30, midY, 30, 0, 2016);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_CROSS] && axes[PAD_RIGHTX] > 0.3f);
    TouchControlsCoreFingerUp(2, midX + 30, midY, false, 2400);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_CROSS]);

    // The non-Reprisal layout keeps its mid-screen action button.
    context = GameplayContext();
    context.bHasAction = false;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreGetSnapshot(&layout);
    CHECK(layout.aButtons[TOUCH_BTN_ACTION].bVisible && layout.aButtons[TOUCH_BTN_INVENTORY].bVisible);
    CHECK(layout.aButtons[TOUCH_BTN_ACTION].fX > w / 2);
}

static void TestReprisalTapToInteract() {
    SettingsResetAll();
    TouchControlsCoreReset();
    const STouchViewportSDL view = PhoneViewport();
    const float x = view.fWidth * 0.7f;
    const float y = view.fHeight * 0.3f;
    STouchContextSDL context = ReprisalContext();
    bool buttons[PAD_BUTTON_COUNT];
    float axes[PAD_AXIS_COUNT];
    SampleFrame(view, context, buttons, axes);

    // A quick tap on the right side performs the highlighted action.
    TouchControlsCoreFingerDown(1, x, y, 1000);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_CROSS]);
    TouchControlsCoreFingerUp(1, x + 2, y + 1, false, 1120);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_CROSS] && !buttons[PAD_CIRCLE]);
    for (int i = 0; i < 4; i++)
        SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_CROSS]);

    // Without an action it picks up.
    context.bHasAction = false;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreFingerDown(2, x, y, 2000);
    TouchControlsCoreFingerUp(2, x, y, false, 2080);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_CIRCLE] && !buttons[PAD_CROSS]);
    for (int i = 0; i < 4; i++)
        SampleFrame(view, context, buttons, axes);

    // A slow press or a drag does nothing.
    context.bHasAction = true;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreFingerDown(3, x, y, 3000);
    TouchControlsCoreFingerUp(3, x, y, false, 3300);
    TouchControlsCoreFingerDown(4, x, y, 4000);
    TouchControlsCoreFingerMotion(4, x + 40, y, 40, 0, 4050);
    TouchControlsCoreFingerUp(4, x + 40, y, false, 4100);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_CROSS] && !buttons[PAD_CIRCLE]);

    // The non-Reprisal layout ignores taps on the camera side.
    context = GameplayContext();
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreFingerDown(5, x, y, 5000);
    TouchControlsCoreFingerUp(5, x, y, false, 5080);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_CROSS] && !buttons[PAD_CIRCLE]);
}

static void TestReprisalWeaponPanel() {
    SettingsResetAll();
    TouchControlsCoreReset();
    const STouchViewportSDL view = PhoneViewport();
    STouchContextSDL context = ReprisalContext();
    bool buttons[PAD_BUTTON_COUNT];
    float axes[PAD_AXIS_COUNT];
    SampleFrame(view, context, buttons, axes);
    // The panel is 0.42 heights wide, centred, from 0.804 heights down on this phone.
    const float x = view.fWidth * 0.5f + view.fHeight * 0.15f;
    const float y = view.fHeight * 0.85f;

    // A tap holsters (one Square pulse) and never turns the camera.
    TouchControlsCoreFingerDown(1, x, y, 1000);
    TouchControlsCoreFingerMotion(1, x + 6, y, 6, 0, 1030);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_SQUARE] && axes[PAD_RIGHTX] == 0 && axes[PAD_LEFTX] == 0);
    TouchControlsCoreFingerUp(1, x + 6, y, false, 1100);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_SQUARE]);
    for (int i = 0; i < 4; i++)
        SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_SQUARE]);

    // A long press holds Square for the inventory, through its opening, and
    // lifting releases it without another pulse.
    TouchControlsCoreFingerDown(2, x, y, 2000);
    for (int i = 0; i < 18; i++) {
        SampleFrame(view, context, buttons, axes);
        CHECK(!buttons[PAD_SQUARE]);
    }
    for (int i = 0; i < 6; i++)
        SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_SQUARE]);
    context.eMode = TOUCH_MODE_INVENTORY;
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_SQUARE]);
    TouchControlsCoreFingerMotion(2, x + 60, y, 60, 0, 2500);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_SQUARE] && buttons[PAD_RIGHT]);
    TouchControlsCoreFingerUp(2, x + 60, y, false, 2600);
    for (int i = 0; i < 4; i++) {
        SampleFrame(view, context, buttons, axes);
        CHECK(!buttons[PAD_SQUARE]);
    }

    // The non-Reprisal layout has no panel there.
    context = GameplayContext();
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreFingerDown(3, x, y, 3000);
    TouchControlsCoreFingerUp(3, x, y, false, 3080);
    for (int i = 0; i < 3; i++) {
        SampleFrame(view, context, buttons, axes);
        CHECK(!buttons[PAD_SQUARE]);
    }
}

static void TestReprisalThreeFingerPause() {
    SettingsResetAll();
    TouchControlsCoreReset();
    const STouchViewportSDL view = PhoneViewport();
    STouchContextSDL context = ReprisalContext();
    bool buttons[PAD_BUTTON_COUNT];
    float axes[PAD_AXIS_COUNT];
    STouchRenderSnapshotSDL layout;
    SampleFrame(view, context, buttons, axes);
    TouchControlsCoreGetSnapshot(&layout);
    const STouchButtonRectSDL fire = layout.aButtons[TOUCH_BTN_FIRE];

    // Stick, fire and look fingers landing together: no movement, fire or
    // look once the third arrives, and a quick release pauses.
    TouchControlsCoreFingerDown(1, 180, 260, 1000);
    TouchControlsCoreFingerMotion(1, 220, 260, 40, 0, 1010);
    TouchControlsCoreFingerDown(2, fire.fX, fire.fY, 1060);
    TouchControlsCoreFingerDown(3, view.fWidth * 0.62f, view.fHeight * 0.25f, 1120);
    TouchControlsCoreFingerMotion(3, view.fWidth * 0.62f + 20, view.fHeight * 0.25f, 20, 0, 1130);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_RIGHT1] && !buttons[PAD_START]);
    CHECK(axes[PAD_LEFTX] == 0 && axes[PAD_RIGHTX] == 0);
    TouchControlsCoreFingerUp(1, 220, 260, false, 1200);
    TouchControlsCoreFingerUp(2, fire.fX, fire.fY, false, 1210);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_START]);
    TouchControlsCoreFingerUp(3, view.fWidth * 0.62f + 20, view.fHeight * 0.25f, false, 1220);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_START] && !buttons[PAD_CROSS]);
    for (int i = 0; i < 4; i++)
        SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_START]);

    // A three-finger swipe pauses as soon as it travels 8% of the height,
    // once, and lifting afterwards does not pause again.
    const float startY = view.fHeight * 0.3f;
    const float drop = view.fHeight * 0.1f;
    for (int i = 0; i < 3; i++)
        TouchControlsCoreFingerDown(10 + i, view.fWidth * (0.55f + 0.1f * i), startY, 2000 + i * 40);
    for (int i = 0; i < 3; i++)
        TouchControlsCoreFingerMotion(10 + i, view.fWidth * (0.55f + 0.1f * i), startY + drop, 0, drop, 2200);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_START] && axes[PAD_RIGHTY] == 0);
    for (int i = 0; i < 4; i++)
        SampleFrame(view, context, buttons, axes);
    for (int i = 0; i < 3; i++)
        TouchControlsCoreFingerUp(10 + i, view.fWidth * (0.55f + 0.1f * i), startY + drop, false, 2300);
    for (int i = 0; i < 3; i++) {
        SampleFrame(view, context, buttons, axes);
        CHECK(!buttons[PAD_START]);
    }

    // Fingers further apart than 250 ms are separate touches.
    TouchControlsCoreFingerDown(20, 180, 260, 3000);
    TouchControlsCoreFingerDown(21, view.fWidth * 0.6f, view.fHeight * 0.25f, 3200);
    TouchControlsCoreFingerDown(22, view.fWidth * 0.7f, view.fHeight * 0.25f, 3400);
    TouchControlsCoreFingerMotion(20, 230, 260, 50, 0, 3410);
    SampleFrame(view, context, buttons, axes);
    CHECK(axes[PAD_LEFTX] > 0.3f);
    TouchControlsCoreFingerUp(20, 230, 260, false, 3500);
    TouchControlsCoreFingerUp(21, view.fWidth * 0.6f, view.fHeight * 0.25f, true, 3500);
    TouchControlsCoreFingerUp(22, view.fWidth * 0.7f, view.fHeight * 0.25f, true, 3500);
    SampleFrame(view, context, buttons, axes);
    CHECK(!buttons[PAD_START]);

    // The non-Reprisal layout has no three-finger pause.
    context = GameplayContext();
    SampleFrame(view, context, buttons, axes);
    for (int i = 0; i < 3; i++)
        TouchControlsCoreFingerDown(30 + i, view.fWidth * (0.55f + 0.1f * i), startY, 4000 + i * 10);
    for (int i = 0; i < 3; i++)
        TouchControlsCoreFingerUp(30 + i, view.fWidth * (0.55f + 0.1f * i), startY, false, 4100);
    for (int i = 0; i < 3; i++) {
        SampleFrame(view, context, buttons, axes);
        CHECK(!buttons[PAD_START]);
    }
}

static void TestReprisalButtonScaleAndOpacity() {
    SettingsResetAll();
    TouchControlsCoreReset();
    const STouchViewportSDL view = PhoneViewport();
    STouchContextSDL context = ReprisalContext();
    STouchRenderSnapshotSDL layout;
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    const STouchButtonRectSDL fire = layout.aButtons[TOUCH_BTN_FIRE];
    const STouchButtonRectSDL briefing = layout.aButtons[TOUCH_BTN_BRIEFING];
    Settings().touchButtonScale[TOUCH_BTN_FIRE] = 1.5f;
    Settings().touchButtonOpacity[TOUCH_BTN_FIRE] = 0.4f;
    Settings().touchButtonScale[TOUCH_BTN_BRIEFING] = 1.5f;
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&layout);
    const STouchButtonRectSDL &bigFire = layout.aButtons[TOUCH_BTN_FIRE];
    CHECK(SDL_fabsf(bigFire.fW - fire.fW * 1.5f) < 0.01f && SDL_fabsf(bigFire.fAlpha - fire.fAlpha * 0.4f) < 0.001f);
    CHECK(SDL_fabsf(bigFire.fY - fire.fY) < 0.5f);
    // Pills grow about their centre (vertically the safe area may push them down).
    const STouchButtonRectSDL &bigBriefing = layout.aButtons[TOUCH_BTN_BRIEFING];
    CHECK(SDL_fabsf(bigBriefing.fW - briefing.fW * 1.5f) < 0.01f);
    CHECK(SDL_fabsf(bigBriefing.fX + bigBriefing.fW * 0.5f - (briefing.fX + briefing.fW * 0.5f)) < 0.5f);
    // A touch beyond the old edge reaches the larger button.
    bool buttons[PAD_BUTTON_COUNT];
    float axes[PAD_AXIS_COUNT];
    const float edgeY = bigFire.fY + bigFire.fW * 0.9f;
    CHECK(edgeY - fire.fY > fire.fW + 10.0f);
    TouchControlsCoreFingerDown(1, bigFire.fX, edgeY, 1000);
    SampleFrame(view, context, buttons, axes);
    CHECK(buttons[PAD_RIGHT1]);
    TouchControlsCoreFingerUp(1, bigFire.fX, edgeY, false, 1100);

    // Per-button scale and opacity belong to the Reprisal layout only.
    context.bReprisalLayout = false;
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    STouchRenderSnapshotSDL plain;
    TouchControlsCoreGetSnapshot(&plain);
    Settings().touchButtonScale[TOUCH_BTN_FIRE] = 1.0f;
    Settings().touchButtonOpacity[TOUCH_BTN_FIRE] = 1.0f;
    STouchRenderSnapshotSDL reference;
    TouchControlsCoreStepFrame(view, context, 0, nullptr);
    TouchControlsCoreGetSnapshot(&reference);
    CHECK(plain.aButtons[TOUCH_BTN_FIRE].fW == reference.aButtons[TOUCH_BTN_FIRE].fW);
    CHECK(plain.aButtons[TOUCH_BTN_FIRE].fAlpha == reference.aButtons[TOUCH_BTN_FIRE].fAlpha);
}

static void TestMultiTouchMoveAimFire() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);
    TouchControlsSetHapticCallback(TestHapticCallback);
    s_lHapticCalls = 0;

    const STouchViewportSDL V = PhoneViewport();
    const STouchContextSDL C = GameplayContext();
    bool abButtons[PAD_BUTTON_COUNT];
    float afAxes[PAD_AXIS_COUNT];
    bool bDirectLook = false;
    bool bInstinct = false;

    SampleFrame(V, C, abButtons, afAxes, &bDirectLook, &bInstinct);
    STouchRenderSnapshotSDL Snap;
    TouchControlsCoreGetSnapshot(&Snap);

    // Finger 1: Left floating stick touches down and pushes forward-right.
    CHECK(TouchControlsCoreFingerDown(10, 180.0f, 260.0f, 1000));
    CHECK(TouchControlsCoreFingerMotion(10, 220.0f, 220.0f, 40.0f, -40.0f, 1016));

    // Finger 2: Simultaneously presses Fire AND drags to aim!
    const float fFireX = Snap.aButtons[TOUCH_BTN_FIRE].fX;
    const float fFireY = Snap.aButtons[TOUCH_BTN_FIRE].fY;
    CHECK(TouchControlsCoreFingerDown(20, fFireX, fFireY, 1016));
    CHECK(TouchControlsCoreFingerMotion(20, fFireX + 24.0f, fFireY - 12.0f, 24.0f, -12.0f, 1032));

    SampleFrame(V, C, abButtons, afAxes, &bDirectLook, &bInstinct);
    CHECK(abButtons[PAD_RIGHT1]); // Fire held!
    CHECK(afAxes[PAD_LEFTX] > 0.3f); // Moving right!
    CHECK(afAxes[PAD_LEFTY] < -0.3f); // Moving forward!
    CHECK(bDirectLook);
    CHECK(afAxes[PAD_RIGHTX] > 0.5f); // Aiming right while firing!
    CHECK(afAxes[PAD_RIGHTY] < -0.2f); // Aiming up while firing!
    CHECK(s_lHapticCalls > 0);

    // Next frame with no drag: look delta resets to zero, stick & fire stay held!
    SampleFrame(V, C, abButtons, afAxes, &bDirectLook, &bInstinct);
    CHECK(abButtons[PAD_RIGHT1]);
    CHECK(afAxes[PAD_LEFTX] > 0.3f);
    CHECK(!bDirectLook);
    CHECK(SDL_fabsf(afAxes[PAD_RIGHTX]) < 1e-4f);

    // Connecting a controller mid-hold releases every virtual input cleanly!
    TouchControlsCoreSetGamepadConnected(true);
    SampleFrame(V, C, abButtons, afAxes, &bDirectLook, &bInstinct);
    CHECK(!abButtons[PAD_RIGHT1]);
    CHECK(SDL_fabsf(afAxes[PAD_LEFTX]) < 1e-4f);
}

static void TestSneakToggleAndInstinctHybrid() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);

    const STouchViewportSDL V = PhoneViewport();
    const STouchContextSDL C = GameplayContext();
    bool abButtons[PAD_BUTTON_COUNT];
    float afAxes[PAD_AXIS_COUNT];
    bool bDirectLook = false;
    bool bInstinct = false;

    SampleFrame(V, C, abButtons, afAxes);
    STouchRenderSnapshotSDL Snap;
    TouchControlsCoreGetSnapshot(&Snap);

    // Tap Sneak -> toggles PAD_LEFT1 ON.
    const float fSneakX = Snap.aButtons[TOUCH_BTN_SNEAK].fX;
    const float fSneakY = Snap.aButtons[TOUCH_BTN_SNEAK].fY;
    TouchControlsCoreFingerDown(1, fSneakX, fSneakY, 100);
    TouchControlsCoreFingerUp(1, fSneakX, fSneakY, false, 150);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(abButtons[PAD_LEFT1]);

    // Tap Sneak again -> toggles PAD_LEFT1 OFF.
    TouchControlsCoreFingerDown(2, fSneakX, fSneakY, 200);
    TouchControlsCoreFingerUp(2, fSneakX, fSneakY, false, 250);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(!abButtons[PAD_LEFT1]);

    // Quick tap Instinct -> toggles Instinct ON.
    const float fInstX = Snap.aButtons[TOUCH_BTN_INSTINCT].fX;
    const float fInstY = Snap.aButtons[TOUCH_BTN_INSTINCT].fY;
    TouchControlsCoreFingerDown(3, fInstX, fInstY, 300);
    TouchControlsCoreFingerUp(3, fInstX, fInstY, false, 380);
    SampleFrame(V, C, abButtons, afAxes, &bDirectLook, &bInstinct);
    CHECK(bInstinct);

    // Long hold Instinct (> 220 ms) -> active while held, turns OFF on release!
    TouchControlsCoreFingerDown(4, fInstX, fInstY, 500);
    SampleFrame(V, C, abButtons, afAxes, &bDirectLook, &bInstinct);
    CHECK(bInstinct);
    TouchControlsCoreFingerUp(4, fInstX, fInstY, false, 900);
    SampleFrame(V, C, abButtons, afAxes, &bDirectLook, &bInstinct);
    CHECK(!bInstinct);
}

static void TestInventoryLatchAndSwipe() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);

    const STouchViewportSDL V = PhoneViewport();
    STouchContextSDL C = GameplayContext();
    bool abButtons[PAD_BUTTON_COUNT];
    float afAxes[PAD_AXIS_COUNT];

    SampleFrame(V, C, abButtons, afAxes);
    STouchRenderSnapshotSDL Snap;
    TouchControlsCoreGetSnapshot(&Snap);

    // Tap Inventory -> latches PAD_SQUARE held!
    const float fInvX = Snap.aButtons[TOUCH_BTN_INVENTORY].fX;
    const float fInvY = Snap.aButtons[TOUCH_BTN_INVENTORY].fY;
    TouchControlsCoreFingerDown(1, fInvX, fInvY, 100);
    TouchControlsCoreFingerUp(1, fInvX, fInvY, false, 150);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(abButtons[PAD_SQUARE]);

    // Game transitions into TOUCH_MODE_INVENTORY.
    C.eMode = TOUCH_MODE_INVENTORY;
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(abButtons[PAD_SQUARE]);

    // Swipe right across the screen -> pulses PAD_RIGHT while keeping PAD_SQUARE latched!
    TouchControlsCoreFingerDown(2, 300.0f, 200.0f, 300);
    TouchControlsCoreFingerMotion(2, 360.0f, 200.0f, 60.0f, 0.0f, 320);
    TouchControlsCoreFingerUp(2, 360.0f, 200.0f, false, 340);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(abButtons[PAD_SQUARE]);
    CHECK(abButtons[PAD_RIGHT]);

    // Tap EQUIP -> releases PAD_SQUARE latch!
    TouchControlsCoreGetSnapshot(&Snap);
    const STouchButtonRectSDL &Equip = Snap.aButtons[TOUCH_BTN_INV_EQUIP];
    CHECK(Equip.bVisible);
    TouchControlsCoreFingerDown(3, Equip.fX + Equip.fW * 0.5f, Equip.fY + Equip.fH * 0.5f, 400);
    TouchControlsCoreFingerUp(3, Equip.fX + Equip.fW * 0.5f, Equip.fY + Equip.fH * 0.5f, false, 440);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(!abButtons[PAD_SQUARE]);
}

static void TestMapPanAndPinchZoom() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);

    const STouchViewportSDL V = PhoneViewport();
    STouchContextSDL C;
    SDL_zero(C);
    C.eMode = TOUCH_MODE_MAP;
    bool abButtons[PAD_BUTTON_COUNT];
    float afAxes[PAD_AXIS_COUNT];

    SampleFrame(V, C, abButtons, afAxes);

    // 1-finger drag pans map via right stick.
    TouchControlsCoreFingerDown(1, 400.0f, 200.0f, 100);
    TouchControlsCoreFingerMotion(1, 450.0f, 220.0f, 50.0f, 20.0f, 116);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(afAxes[PAD_RIGHTX] < -0.5f);
    CHECK(afAxes[PAD_RIGHTY] < -0.2f);

    // 2nd finger down -> pinch out zooms map via left Y axis!
    TouchControlsCoreFingerDown(2, 500.0f, 220.0f, 132);
    TouchControlsCoreFingerMotion(2, 560.0f, 220.0f, 60.0f, 0.0f, 148);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(afAxes[PAD_LEFTY] > 0.5f);

    TouchControlsCoreFingerUp(2, 560.0f, 220.0f, false, 164);
    TouchControlsCoreFingerUp(1, 450.0f, 220.0f, false, 164);
}

static void TestActionHoldAndSlideAndMenuTap() {
    SettingsResetAll();
    TouchControlsCoreReset();
    TouchControlsCoreSetForceSupported(1);
    TouchControlsCoreSetGamepadConnected(false);

    const STouchViewportSDL V = PhoneViewport();
    STouchContextSDL C = GameplayContext();
    bool abButtons[PAD_BUTTON_COUNT];
    float afAxes[PAD_AXIS_COUNT];

    SampleFrame(V, C, abButtons, afAxes);
    STouchRenderSnapshotSDL Snap;
    TouchControlsCoreGetSnapshot(&Snap);

    // Hold Action > 200ms and drag down -> keeps PAD_CROSS held and pulses PAD_DOWN!
    const float fActX = Snap.aButtons[TOUCH_BTN_ACTION].fX;
    const float fActY = Snap.aButtons[TOUCH_BTN_ACTION].fY;
    TouchControlsCoreFingerDown(1, fActX, fActY, 1000);
    TouchControlsCoreFingerMotion(1, fActX, fActY + 45.0f, 0.0f, 45.0f, 1250);
    SampleFrame(V, C, abButtons, afAxes);
    CHECK(abButtons[PAD_CROSS]);
    CHECK(abButtons[PAD_DOWN]);
    TouchControlsCoreFingerUp(1, fActX, fActY + 45.0f, false, 1300);

    // Menu direct tap produces pending menu tap on finger up.
    SDL_zero(C);
    C.eMode = TOUCH_MODE_MENU;
    STouchMenuTapSDL MenuTap;
    SDL_zero(MenuTap);
    SampleFrame(V, C, abButtons, afAxes, 0, 0, &MenuTap);
    TouchControlsCoreFingerDown(2, 420.0f, 180.0f, 2000);
    SampleFrame(V, C, abButtons, afAxes, 0, 0, &MenuTap);
    CHECK(MenuTap.bPending && MenuTap.bFocusOnly);
    TouchControlsCoreFingerUp(2, 422.0f, 181.0f, false, 2060);
    SampleFrame(V, C, abButtons, afAxes, 0, 0, &MenuTap);
    CHECK(MenuTap.bPending && !MenuTap.bFocusOnly);
    CHECK(SDL_fabsf(MenuTap.fWindowX - 422.0f) < 0.5f);
}

int main() {
    TestControllerAutoHandoff();
    TestSafeAreaAndLayout();
    TestMirroredLayoutAndLookStick();
    TestReprisalLayout();
    TestReprisalContextualButtons();
    TestReprisalTapToInteract();
    TestReprisalWeaponPanel();
    TestReprisalThreeFingerPause();
    TestReprisalButtonScaleAndOpacity();
    TestMultiTouchMoveAimFire();
    TestSneakToggleAndInstinctHybrid();
    TestInventoryLatchAndSwipe();
    TestMapPanAndPinchZoom();
    TestActionHoldAndSlideAndMenuTap();

    SDL_Log("touch_controls_test: %d checks, %d failures", s_lChecks, s_lFailures);
    return s_lFailures == 0 ? 0 : 1;
}
