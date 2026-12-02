#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_TOUCHCONTROLSSDL_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_TOUCHCONTROLSSDL_H

#include "engine/system/_sdl/sysinputsdl.h"
#include <SDL3/SDL.h>

enum ETouchModeSDL {
    TOUCH_MODE_HIDDEN = 0,
    TOUCH_MODE_GAMEPLAY,
    TOUCH_MODE_INVENTORY,
    TOUCH_MODE_ACTION_LIST,
    TOUCH_MODE_MAP,
    TOUCH_MODE_MENU,
    TOUCH_MODE_NEWSPAPER,
    TOUCH_MODE_MOVIE,
    TOUCH_MODE_DEATH
};

enum ETouchButtonIdSDL {
    TOUCH_BTN_NONE = -1,
    // Gameplay controls
    TOUCH_BTN_FIRE = 0,
    TOUCH_BTN_FIRE_LEFT,
    TOUCH_BTN_ACTION,
    TOUCH_BTN_PICKUP,
    TOUCH_BTN_HOLSTER,
    TOUCH_BTN_INVENTORY,
    TOUCH_BTN_RELOAD,
    TOUCH_BTN_DROP,
    TOUCH_BTN_THROW,
    TOUCH_BTN_SNEAK,
    TOUCH_BTN_INSTINCT,
    TOUCH_BTN_CAMERA,
    TOUCH_BTN_ZOOM_IN,
    TOUCH_BTN_ZOOM_OUT,
    // Top utility strip
    TOUCH_BTN_MAP,
    TOUCH_BTN_BRIEFING,
    TOUCH_BTN_PAUSE,
    // Inventory carousel overlay
    TOUCH_BTN_INV_PREV,
    TOUCH_BTN_INV_NEXT,
    TOUCH_BTN_INV_EQUIP,
    // Action / Pickup / Container list overlay
    TOUCH_BTN_LIST_UP,
    TOUCH_BTN_LIST_DOWN,
    TOUCH_BTN_LIST_CONFIRM,
    TOUCH_BTN_LIST_CANCEL,
    // Pause map overlay
    TOUCH_BTN_MAP_CLOSE,
    TOUCH_BTN_MAP_LEGEND,
    TOUCH_BTN_MAP_LIST,
    TOUCH_BTN_MAP_FLOOR_UP,
    TOUCH_BTN_MAP_FLOOR_DOWN,
    TOUCH_BTN_MAP_ZOOM_IN,
    TOUCH_BTN_MAP_ZOOM_OUT,
    // Menu navigation overlay
    TOUCH_BTN_MENU_UP,
    TOUCH_BTN_MENU_DOWN,
    TOUCH_BTN_MENU_LEFT,
    TOUCH_BTN_MENU_RIGHT,
    TOUCH_BTN_MENU_SELECT,
    TOUCH_BTN_MENU_BACK,
    TOUCH_BTN_MENU_L1,
    TOUCH_BTN_MENU_R1,
    // Newspaper overlay
    TOUCH_BTN_NEWS_ZOOM_IN,
    TOUCH_BTN_NEWS_ZOOM_OUT,
    TOUCH_BTN_NEWS_CONTINUE,
    // Movie / Cutscene / Death overlay
    TOUCH_BTN_SKIP,
    TOUCH_BTN_CONTINUE,
    TOUCH_BTN_COUNT
};

struct STouchViewportSDL {
    float fWidth;
    float fHeight;
    float fSafeLeft;
    float fSafeTop;
    float fSafeRight;
    float fSafeBottom;
};

struct STouchContextSDL {
    ETouchModeSDL eMode;
    bool bCrouching;
    bool bFirstPerson;
    bool bFirstPersonAllowed;
    bool bScoped;
    bool bBinoculars;
    bool bKeyhole;
    bool bInCloset;
    bool bHasWeapon;
    bool bHasFirearm;
    bool bHasItem;
    bool bCanThrow;
    bool bIsThrowing;
    bool bDragging;
    bool bHumanShield;
    bool bHasAction;
    bool bMultiAction;
    bool bHasPickup;
    bool bMultiPickup;
    bool bHasDrop;
    bool bHasInstinct;
    bool bCompassVisible;
    bool bReprisalLayout;
    bool bActionListOpen;
    bool bPickupListOpen;
    bool bContainerListOpen;
    bool bTitleScreen;
    bool bCanTabNav;
    bool bLastStand;
    char szActionLabel[48];
    char szPickupLabel[48];
    char szDropLabel[48];
    // A syringe (EHM3ItemCategory SYRINGE) is in the right hand.
    bool bHasSyringe;
    // The EHM3Action (hitman3/gui/ingamemenus.h) of the first action entry;
    // the Reprisal layout picks the contextual action icon from it.
    int32 lActionType;
};

struct STouchButtonRectSDL {
    ETouchButtonIdSDL eId;
    bool bVisible;
    bool bCircle;
    bool bEnabled;
    bool bActive;
    bool bHighlighted;
    float fX; // Center X (circle) or min X (pill)
    float fY; // Center Y (circle) or min Y (pill)
    float fW; // Radius (circle) or width (pill)
    float fH; // Radius (circle) or height (pill)
    float fAlpha;
    const char *pszLabel;
};

struct STouchStickStateSDL {
    bool bVisible;
    bool bActive;
    float fHomeX;
    float fHomeY;
    float fOriginX;
    float fOriginY;
    float fThumbX;
    float fThumbY;
    float fRadius;
    float fAxisX;
    float fAxisY;
    float fMagnitude;
};

struct STouchRippleSDL {
    bool bActive;
    float fX;
    float fY;
    float fAge;
};

struct STouchMenuTapSDL {
    bool bPending;
    bool bFocusOnly;
    float fWindowX;
    float fWindowY;
};

struct STouchRenderSnapshotSDL {
    ETouchModeSDL eMode;
    STouchViewportSDL Viewport;
    STouchContextSDL Context;
    STouchStickStateSDL Stick;
    STouchStickStateSDL LookStick;
    STouchButtonRectSDL aButtons[TOUCH_BTN_COUNT];
    float afButtonPress[TOUCH_BTN_COUNT];
    float fThrowCharge;
    float fSkipPromptAlpha;
    bool bInventoryLatched;
    bool bSneakToggled;
    bool bInstinctActive;
    STouchRippleSDL aRipples[4];
};

// Platform and activation state.
bool TouchControlsSupported();
bool TouchControlsActive();
void TouchControlsReset();
void TouchControlsSceneUnload();
void TouchControlsNotifyGamepadConnected(bool bConnected);
void TouchControlsNotifyExternalInput();
void TouchControlsSetHapticCallback(void (*fnHaptic)(int32 lStrength));

// Per-event and per-frame hooks called by sysinputsdl, movementoverridesdl,
// modluagame and debugui.
bool TouchControlsHandleEvent(const SDL_Event &Event, SDL_Window *pWindow);
void TouchControlsBeginFrame(SDL_Window *pWindow);
void TouchControlsApply(bool *pbButtons, float *pfAxes);
bool TouchControlsDirectLookActive();
bool TouchControlsModBindingHeld(const char *pszModId, const char *pszBindingId);
void TouchControlsDraw();
bool TouchControlsEditLayout(SDL_Window *window);

// Core helpers shared between touchcontrolscore.cpp, touchcontrolssdl.cpp,
// and the native unit tests (tools/port/tests/touch_controls_test.cpp).
void TouchControlsCoreReset();
void TouchControlsCoreSetGamepadConnected(bool bConnected);
void TouchControlsCoreSetExternalInput(bool bExternal);
void TouchControlsCoreSetForceSupported(int32 lForce); // -1 default, 0 off, 1 on
bool TouchControlsCoreSupported();
bool TouchControlsCoreActive(bool bDebugUiOpen);
void TouchControlsCoreStepFrame(const STouchViewportSDL &Viewport, const STouchContextSDL &Context, float fDeltaSeconds,
    STouchMenuTapSDL *pMenuTapOut);
bool TouchControlsCoreFingerDown(SDL_FingerID FingerId, float fX, float fY, uint64 lNowMs);
bool TouchControlsCoreFingerMotion(SDL_FingerID FingerId, float fX, float fY, float fDx, float fDy, uint64 lNowMs);
bool TouchControlsCoreFingerUp(SDL_FingerID FingerId, float fX, float fY, bool bCanceled, uint64 lNowMs);
void TouchControlsCoreBackButton();
void TouchControlsCoreSample(bool *pbButtons, float *pfAxes, bool *pbDirectLook, bool *pbInstinctHeld);
void TouchControlsCoreGetSnapshot(STouchRenderSnapshotSDL *pSnapshot);

#endif
