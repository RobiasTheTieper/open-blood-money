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
    TestMultiTouchMoveAimFire();
    TestSneakToggleAndInstinctHybrid();
    TestInventoryLatchAndSwipe();
    TestMapPanAndPinchZoom();
    TestActionHoldAndSlideAndMenuTap();

    SDL_Log("touch_controls_test: %d checks, %d failures", s_lChecks, s_lFailures);
    return s_lFailures == 0 ? 0 : 1;
}
