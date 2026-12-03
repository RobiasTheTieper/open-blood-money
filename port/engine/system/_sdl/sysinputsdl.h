#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_SYSINPUTSDL_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_SYSINPUTSDL_H

#include "engine/system/sysinput.h"
#include "engine/system/_sdl/inputportsdl.h"
#include <SDL3/SDL.h>

enum EPadButton {
    PAD_LEFT2 = 0,
    PAD_RIGHT2 = 1,
    PAD_LEFT1 = 2,
    PAD_RIGHT1 = 3,
    PAD_TRIANGLE = 4,
    PAD_CIRCLE = 5,
    PAD_CROSS = 6,
    PAD_SQUARE = 7,
    PAD_SELECT = 8,
    PAD_LEFTSTICK = 9,
    PAD_RIGHTSTICK = 10,
    PAD_START = 11,
    PAD_UP = 12,
    PAD_RIGHT = 13,
    PAD_DOWN = 14,
    PAD_LEFT = 15,
    PAD_BUTTON_COUNT = 16
};

enum EPadAxis {
    PAD_LEFTX = 0,
    PAD_LEFTY = 1,
    PAD_RIGHTX = 2,
    PAD_RIGHTY = 3,
    PAD_AXIS_COUNT = 4
};

class ZGameControlDeviceSDL : public ZGameControlDevice {
public:
    ZGameControlDeviceSDL();
    virtual ~ZGameControlDeviceSDL();
    virtual int Initialize();
    virtual int DigitalCount() const;
    virtual char *DigitalName(int nr) const;
    virtual void Update();
    virtual bool Connected();
    virtual void RumbleSetPitch(int iActuator, float fValue);

    void Open(SDL_JoystickID Id);
    void Close(SDL_JoystickID Id);
    void SendRumble();

    SDL_Gamepad *m_pGamepad;
    int32 m_iInactiveTime;
    int32 m_iCurrentTime;
    float m_fRumbleLarge;
    float m_fRumbleSmall;
};

enum EMouseButton {
    MOUSE_LEFT = 0,
    MOUSE_RIGHT = 1,
    MOUSE_MIDDLE = 2,
    MOUSE_BUTTON4 = 3,
    MOUSE_BUTTON5 = 4,
    MOUSE_WHEEL_UP = 5,
    MOUSE_WHEEL_DOWN = 6,
    MOUSE_BUTTON_COUNT = 7
};

enum EMouseAxis {
    MOUSE_X = 0,
    MOUSE_Y = 1,
    MOUSE_WHEEL = 2,
    MOUSE_AXIS_COUNT = 3
};

// The "ms" device of the PC bindings. Its axes are relative: rel(ms,x) reads
// the motion since the previous update, in pixels times the launcher's
// sensitivity. Wheel notches arrive as one-update presses of wheelup and
// wheeldown, which is what tap() needs.
class ZMouseDeviceSDL : public ZInputDevice {
public:
    ZMouseDeviceSDL();
    virtual ~ZMouseDeviceSDL();
    void SampleFrame(bool enabled);
    virtual bool Connected();

    void AddWheel(float fNotches);
    void SetCaptured(SDL_Window *pWindow);
    void Move(int32 lAxis, float fDelta);

    SDL_Window *m_pCaptureWindow;
    float m_fWheel;
    int32 m_lWheelPending[2];
    bool m_bWheelDown[2];
    bool m_bActivity;
};

// The "kb" device of the PC bindings: one digital control per SDL scancode,
// named the way IOI's bindings name keys (kb,lctrl), (kb,spc), (kb,f1).
class ZKeyboardDeviceSDL : public ZInputDevice {
public:
    ZKeyboardDeviceSDL();
    virtual ~ZKeyboardDeviceSDL();
    virtual void Update();
    virtual bool Connected();

    bool m_bActivity;
};

class ZSysInputSDL : public ZSysInput {
public:
    ZSysInputSDL();
    virtual ~ZSysInputSDL();
    virtual int Update();
    virtual void SetActiveController(int iActiveController);
    virtual uint8 SetTimeoutCallback(void (*pCallback)(), int iTimeLimit);
    virtual void UnSetTimeoutCallback();
    virtual bool IsControllerConnected(uint8 iControllerNum);
    virtual void IsDialogAllowed(bool AllowDialog);
    virtual bool IsDialogAllowed();

    void BeginFrame();
    void ClearInactiveTime();

    ZGameControlDeviceSDL *m_pController;
    ZMouseDeviceSDL *m_pMouse;
    ZKeyboardDeviceSDL *m_pKeyboard;
    int32 m_iInactiveTimeLimit;
    void (*m_pTimeoutCallback)();
    bool m_bAllowDialog;
};

// Desktop always exposes keyboard and mouse options. Mobile exposes them
// when the corresponding physical input device is connected.
bool InputHasKeyboard();
bool InputHasMouse();
SDL_Gamepad *InputOpenGamepad(SDL_JoystickID Id);
const char *InputGamepadExtraButtonLabel(SDL_Gamepad *pGamepad, int32 lBind);
void InputHandleEvent(const SDL_Event &Event);
// A key the PC bindings give a gameplay meaning of its own (E, Space, Esc),
// which therefore does not press its emulated pad button in gameplay.
bool InputIsNativeGameplayKey(SDL_Scancode Key);
// A key an OPENBLOOD_INPUT_SCRIPT line holds down this frame.
bool InputScriptKeyDown(SDL_Scancode Key);
// Mouse buttons an input script holds (mouseleft, mouseright, mousemiddle lines).
SDL_MouseButtonFlags InputScriptMouseButtons();
// The input script's tick: its lines count these (one per pad update).
uint32 InputScriptTick();
// The cursor position an input script sets (mouseposx, mouseposy lines), in the
// game's 512 by 448 picture; false when no such line is active.
bool InputScriptMousePosition(float *pfX, float *pfY);
// The mouse motion of this game frame while the cursor is free for a menu
// (not captured), in window points as SDL reports them; input scripts add
// their mousex and mousey lines.
void InputMenuMouseMotion(float *pfX, float *pfY);
// An action held on the keyboard, a gamepad, or by the input script: one of
// the port's actions (EInputActionSDL), or any binding given as its keys and
// its gamepad button (EGamepadBindSDL), such as a mod's (obm.input.binding_down).
bool InputActionHeld(int32 lAction);
bool InputBindingHeld(const SDL_Scancode *pKeys, int32 lKeyCount, int32 lGamepad);
// The factor the look input is scaled by this frame (the aim slowdown).
void InputSetLookScale(float fScale);

// The modern controller layout's translator (InputModernLayout). Once a game frame
// it turns the buttons bound to the PS2 slots into the PS2 pad the game reads, given
// what 47 is doing. The roles name the default bindings: LT is the left2 slot's
// button, A the cross slot's, RS the rightstick slot's. A press belongs to the layout
// or to the plain mapping (each slot's own PS2 button, right1 and right2 swapped as
// InputPadBindingSlot does) from start to release, so no PS2 button changes meaning
// while held. Leaving 47's controls for a menu, a cut sequence or death lets go of
// everything the layout holds. Pulses are short presses the game reads as a tap or a
// fasttap (under 0.2 s, actionsoverridesdl.cpp).
struct SModernPadContextSDL {
    // 47's controls: no menu or list open, no cut sequence or death.
    bool bGameplay;
    // Over 47's controls: the inventory, the action or pickup list, the container
    // list, the map.
    bool bInventoryOpen;
    bool bListOpen;
    bool bContainerOpen;
    bool bMapOpen;
    // In a closet or at a keyhole; the sniper scope; the binoculars.
    bool bCloset;
    bool bScope;
    bool bBinoculars;
    // The right hand's weapon has a scope; fires projectiles.
    bool bSniperWeapon;
    bool bFirearm;
    // Dragging a body or holding a human shield.
    bool bDragOrShield;
    // The action list has an entry; the pickup list's first entry picks something up
    // (not clothes); the action list has a strangle, push, human shield or knock out.
    bool bHasAction;
    bool bHasPickup;
    bool bHasMelee;
    // 47 holds something he can throw (a coin, a knife), and no firearm; he is
    // winding up or making a throw (ThrowItem).
    bool bThrowable;
    bool bThrowing;
};

struct SModernPadOutputSDL {
    bool abPad[PAD_BUTTON_COUNT];
    // EInputModernRequest, new this frame.
    uint32 lRequests;
    // LT held: the shoulder camera, and frame the weapon. RB held: Instinct.
    bool bFocus;
    bool bInstinct;
    // LT let go of a throw it was winding up: the throw is called off.
    bool bThrowCancel;
    // The left stick walks (ModernPadShapeStick), or runs while LB is held.
    bool bWalk;
    bool bSprint;
};

struct SModernPadSDL {
    enum {
        HOLD_MS = 300,
        VIEW_HOLD_MS = 350,
        PULSE_MS = 50,
        MELEE_PULSE_MS = 100,
        INVENTORY_TIMEOUT_MS = 750,
        CANCEL_RETRY_MS = 200,
        // L3 held at least this long reads as held (ThrowItem is holddown).
        THROW_MIN_MS = 260,
        THROW_CHARGE_MS = 450,
        THROW_WAIT_MS = 2000
    };
    enum EOwner {
        OWNER_NONE = 0,
        OWNER_PLAIN = 1,
        OWNER_MODERN = 2,
        // Quiet until let go.
        OWNER_DEAD = 3
    };
    // D-left or D-right holds square until the inventory opens (InventoryMenuOpen)
    // and while it is open; A lets go, which takes the chosen item
    // (InventoryMenuClose).
    enum EInventory {
        INVENTORY_IDLE = 0,
        INVENTORY_OPENING = 1,
        INVENTORY_OPEN = 2
    };
    // B asks the GUI to close the inventory or list unchanged (INPUT_MODERN_CANCEL),
    // again until it has; meanwhile the button that would choose on release
    // (square, or A's cross or circle) stays held.
    enum ECancel {
        CANCEL_NONE = 0,
        CANCEL_INVENTORY = 1,
        CANCEL_LIST = 2
    };
    // With something throwable in hand, LT or RT held holds L3: 47 winds up the
    // throw (ThrowItem, holddown(leftstick); triangle would drop the item). RT
    // pressed during LT's wind-up, or RT let go after its own, lets go: he throws.
    // LT let go first calls the throw off (bThrowCancel). L3 stays down at least
    // THROW_MIN_MS either way, and for a throw until the game has started it: with a controller the
    // game starts ThrowItem only after 0.5 s more (ZHM3InputControl::
    // UpdateBaseActions), and has wound it up THROW_CHARGE_MS, so a quick press
    // still throws well; THROW_WAIT_MS at most.
    enum EThrow {
        THROW_IDLE = 0,
        THROW_WINDUP = 1,
        THROW_LETGO = 2
    };
    struct SButton {
        bool bDown;
        uint8 eOwner;
        // The press's hold fired, or the press was used up.
        bool bDone;
        // The PS2 button the press holds, or -1.
        int32 lTarget;
        uint64 lPressMs;
    };
    SButton aButtons[PAD_BUTTON_COUNT];
    uint64 alPulseFrom[PAD_BUTTON_COUNT];
    uint64 alPulseUntil[PAD_BUTTON_COUNT];
    // The pulse was down at the last step.
    bool abPulseDown[PAD_BUTTON_COUNT];
    uint8 eInventory;
    uint64 lInventoryMs;
    uint8 eCancel;
    int32 lCancelHold;
    uint64 lCancelMs;
    // RS toggles crouching (CrouchSneak, left1 held).
    bool bCrouch;
    uint8 eThrow;
    int32 lThrowButton;
    uint64 lThrowMs;
    // The throw (not called off) waits for the game to start it; when 47 began
    // winding up.
    bool bThrowWait;
    bool bWasThrowing;
    uint64 lThrowingMs;

    void Reset() { SDL_zerop(this); }
    void Step(const bool *pbPhysical, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut);
    bool Owns(int32 lButton, const SModernPadContextSDL &Context) const;
    void Pulse(int32 lButton, uint64 lNowMs, uint64 lMs);
    bool PulseDown(int32 lButton, uint64 lNowMs) const { return lNowMs >= alPulseFrom[lButton] && lNowMs < alPulseUntil[lButton]; }
    void StartThrow(int32 lButton, uint64 lNowMs)
    {
        eThrow = THROW_WINDUP;
        lThrowButton = lButton;
        lThrowMs = lNowMs;
        bThrowWait = false;
    }
    void Press(int32 lButton, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut);
    void Hold(int32 lButton, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut);
    void Release(int32 lButton, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut);
};

// Whether a press of the button starting now belongs to the layout.
inline bool SModernPadSDL::Owns(int32 lButton, const SModernPadContextSDL &Context) const
{
    switch (lButton) {
    // RT fires (right1) everywhere, through the plain mapping's swap; with
    // something throwable in hand it throws.
    case PAD_RIGHT2:
        return Context.bGameplay && Context.bThrowable;
    case PAD_START:
    case PAD_LEFTSTICK:
        return false;
    // B backs out of the inventory, the lists and the map.
    case PAD_CIRCLE:
        return Context.bGameplay || Context.bInventoryOpen || Context.bListOpen || Context.bContainerOpen || Context.bMapOpen;
    // A takes the chosen item in the inventory.
    case PAD_CROSS:
        return Context.bGameplay || Context.bInventoryOpen;
    // View closes the map.
    case PAD_SELECT:
        return Context.bGameplay || Context.bMapOpen;
    case PAD_LEFT:
    case PAD_RIGHT:
        return Context.bGameplay && !Context.bScope && !Context.bBinoculars;
    default:
        return Context.bGameplay;
    }
}

// A pulse after one of the same button waits for a step with the button up, so
// the game sees both. Map (left2) is read only while right2 is up, so those two
// take turns.
inline void SModernPadSDL::Pulse(int32 lButton, uint64 lNowMs, uint64 lMs)
{
    uint64 lFrom = lNowMs;
    if (abPulseDown[lButton] || alPulseUntil[lButton] > lFrom)
        lFrom = SDL_max(lNowMs, alPulseUntil[lButton]) + 1;
    if (lButton == PAD_LEFT2 && alPulseUntil[PAD_RIGHT2] > lFrom)
        lFrom = alPulseUntil[PAD_RIGHT2];
    else if (lButton == PAD_RIGHT2 && alPulseUntil[PAD_LEFT2] > lFrom)
        lFrom = alPulseUntil[PAD_LEFT2];
    alPulseFrom[lButton] = lFrom;
    alPulseUntil[lButton] = lFrom + lMs;
}

inline void SModernPadSDL::Press(int32 lButton, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut)
{
    SButton &Button = aButtons[lButton];
    switch (lButton) {
    case PAD_LEFT2:
        // LT looks through a scoped weapon's scope, or winds up a throw.
        if (Context.bSniperWeapon && !Context.bScope)
            pOut->lRequests |= INPUT_MODERN_SCOPE_IN;
        else if (Context.bThrowable && eThrow == THROW_IDLE)
            StartThrow(PAD_LEFT2, lNowMs);
        break;
    case PAD_RIGHT2:
        // RT throws what LT winds up, or winds up a throw of its own.
        if (eThrow == THROW_WINDUP && lThrowButton == PAD_LEFT2) {
            eThrow = THROW_LETGO;
            bThrowWait = true;
            aButtons[PAD_LEFT2].bDone = true;
        } else if (eThrow == THROW_IDLE) {
            StartThrow(PAD_RIGHT2, lNowMs);
        }
        break;
    case PAD_RIGHTSTICK:
        bCrouch = !bCrouch;
        break;
    case PAD_CROSS:
        if (Context.bInventoryOpen) {
            if (eInventory != INVENTORY_IDLE)
                eInventory = INVENTORY_IDLE;
            else if (eCancel == CANCEL_INVENTORY && lCancelHold == PAD_SQUARE)
                eCancel = CANCEL_NONE;
            else
                Pulse(PAD_SQUARE, lNowMs, PULSE_MS);
            Button.bDone = true;
        }
        // Otherwise A waits: tapped it interacts or picks up (Release), held the
        // list opens for a choice (Hold).
        break;
    case PAD_CIRCLE:
        if (Context.bInventoryOpen) {
            if (eCancel == CANCEL_NONE)
                lCancelHold = eInventory != INVENTORY_IDLE ? PAD_SQUARE : -1;
            eCancel = CANCEL_INVENTORY;
            eInventory = INVENTORY_IDLE;
            lCancelMs = lNowMs;
            pOut->lRequests |= INPUT_MODERN_CANCEL;
            Button.bDone = true;
        } else if (Context.bListOpen || Context.bContainerOpen) {
            // A, which holds the list open, would choose on release.
            SButton &Choose = aButtons[PAD_CROSS];
            if (eCancel == CANCEL_NONE)
                lCancelHold = Choose.bDown && Choose.eOwner == OWNER_MODERN ? Choose.lTarget : -1;
            if (Choose.eOwner == OWNER_MODERN)
                Choose.eOwner = OWNER_DEAD;
            eCancel = CANCEL_LIST;
            lCancelMs = lNowMs;
            pOut->lRequests |= INPUT_MODERN_CANCEL;
            Button.bDone = true;
        } else if (Context.bMapOpen) {
            // ZW_CANCEL closes the map.
            Pulse(PAD_TRIANGLE, lNowMs, PULSE_MS);
            Button.bDone = true;
        }
        break;
    case PAD_UP:
    case PAD_DOWN:
        // Zoom with a scope or binoculars; otherwise holster (Holster, square
        // fasttap) or drop (DropItem, triangle tap).
        if (Context.bScope || Context.bBinoculars)
            Button.lTarget = lButton;
        else
            Pulse(lButton == PAD_UP ? PAD_SQUARE : PAD_TRIANGLE, lNowMs, PULSE_MS);
        break;
    case PAD_LEFT:
    case PAD_RIGHT:
        // A tap opens the inventory at once (INPUT_MODERN_INVENTORY). Square,
        // held meanwhile, opens it as the plain layout does should the GUI not
        // take the request (a menu just closed), and never lets go before the
        // 0.2 s that would make it a holster tap.
        if (eInventory == INVENTORY_IDLE) {
            eInventory = INVENTORY_OPENING;
            lInventoryMs = lNowMs;
            pOut->lRequests |= INPUT_MODERN_INVENTORY;
        }
        break;
    }
}

inline void SModernPadSDL::Hold(int32 lButton, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut)
{
    SButton &Button = aButtons[lButton];
    const uint64 lHeld = lNowMs - Button.lPressMs;
    uint32 lRequest = 0;
    switch (lButton) {
    case PAD_RIGHT1:
        // RB held is Instinct, not a reload.
        if (lHeld >= HOLD_MS)
            Button.bDone = true;
        return;
    case PAD_SELECT:
        // View held: the objectives (Briefing).
        if (lHeld >= VIEW_HOLD_MS && Context.bGameplay) {
            Pulse(PAD_SELECT, lNowMs, PULSE_MS);
            Button.bDone = true;
        }
        return;
    case PAD_CROSS:
        // A held: the action list, or the pickup list, opens for a choice.
        if (lHeld >= HOLD_MS) {
            Button.lTarget = Context.bHasAction || !Context.bHasPickup ? PAD_CROSS : PAD_CIRCLE;
            Button.bDone = true;
        }
        return;
    case PAD_TRIANGLE:
        lRequest = INPUT_MODERN_CLOTHES;
        break;
    case PAD_CIRCLE:
        lRequest = INPUT_MODERN_DRAG;
        break;
    case PAD_SQUARE:
        lRequest = INPUT_MODERN_PLACE;
        break;
    default:
        return;
    }
    if (lHeld >= HOLD_MS) {
        if (Context.bGameplay)
            pOut->lRequests |= lRequest;
        Button.bDone = true;
    }
}

inline void SModernPadSDL::Release(int32 lButton, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut)
{
    if (eThrow == THROW_WINDUP && lButton == lThrowButton) {
        // LT let go calls its throw off; RT let go throws.
        eThrow = THROW_LETGO;
        pOut->bThrowCancel = lButton == PAD_LEFT2;
        bThrowWait = lButton != PAD_LEFT2;
    }
    if (lButton == PAD_LEFT2) {
        if (Context.bScope)
            pOut->lRequests |= INPUT_MODERN_SCOPE_OUT;
        return;
    }
    if (aButtons[lButton].bDone)
        return;
    switch (lButton) {
    case PAD_CROSS:
        // A tapped: interact or pick up, as its prompt says (never a drag).
        if (Context.bGameplay)
            pOut->lRequests |= INPUT_MODERN_INTERACT;
        break;
    case PAD_SELECT:
        // View tapped: the map, opened or closed.
        if (Context.bGameplay || Context.bMapOpen)
            Pulse(PAD_LEFT2, lNowMs, PULSE_MS);
        break;
    case PAD_RIGHT1:
        // RB tapped: reload.
        if (Context.bGameplay)
            Pulse(PAD_RIGHT2, lNowMs, PULSE_MS);
        break;
    case PAD_CIRCLE:
        // B tapped: leave the scope, the binoculars (ScopeHolster), the closet or
        // keyhole (its exit entry, as A), or let go of a body or human shield
        // (DropItem).
        if (!Context.bGameplay)
            break;
        if (Context.bScope)
            pOut->lRequests |= INPUT_MODERN_SCOPE_OUT;
        else if (Context.bBinoculars)
            Pulse(PAD_SQUARE, lNowMs, PULSE_MS);
        else if (Context.bCloset)
            Pulse(PAD_CROSS, lNowMs, PULSE_MS);
        else if (Context.bDragOrShield)
            Pulse(PAD_TRIANGLE, lNowMs, PULSE_MS);
        break;
    case PAD_SQUARE:
        // X tapped: melee. Without a firearm, fire swings or pushes
        // (ZHM3WeaponsControl::ControlUnarmedCombat).
        if (!Context.bGameplay)
            break;
        if (Context.bHasMelee)
            pOut->lRequests |= INPUT_MODERN_MELEE;
        else if (!Context.bFirearm)
            Pulse(PAD_RIGHT1, lNowMs, MELEE_PULSE_MS);
        break;
    }
}

inline void SModernPadSDL::Step(const bool *pbPhysical, const SModernPadContextSDL &Context, uint64 lNowMs, SModernPadOutputSDL *pOut)
{
    SDL_zerop(pOut);
    const bool bOverlay = Context.bInventoryOpen || Context.bListOpen || Context.bContainerOpen || Context.bMapOpen;
    if (!Context.bGameplay && !bOverlay) {
        for (int32 i = 0; i < PAD_BUTTON_COUNT; i++) {
            if (aButtons[i].eOwner == OWNER_MODERN)
                aButtons[i].eOwner = OWNER_DEAD;
        }
        SDL_zeroa(alPulseFrom);
        SDL_zeroa(alPulseUntil);
        SDL_zeroa(abPulseDown);
        eInventory = INVENTORY_IDLE;
        eCancel = CANCEL_NONE;
        bCrouch = false;
        // A menu or cut sequence calls a throw off; L3 still waits out
        // THROW_MIN_MS below.
        if (eThrow == THROW_WINDUP) {
            eThrow = THROW_LETGO;
            pOut->bThrowCancel = true;
        }
        bThrowWait = false;
    }
    for (int32 i = 0; i < PAD_BUTTON_COUNT; i++) {
        SButton &Button = aButtons[i];
        const bool bDown = pbPhysical[i];
        if (bDown && !Button.bDown) {
            Button.bDown = true;
            Button.lPressMs = lNowMs;
            Button.bDone = false;
            Button.lTarget = -1;
            Button.eOwner = Owns(i, Context) ? OWNER_MODERN : OWNER_PLAIN;
            if (Button.eOwner == OWNER_MODERN)
                Press(i, Context, lNowMs, pOut);
        } else if (!bDown && Button.bDown) {
            Button.bDown = false;
            if (Button.eOwner == OWNER_MODERN)
                Release(i, Context, lNowMs, pOut);
            Button.eOwner = OWNER_NONE;
            Button.lTarget = -1;
        } else if (bDown && Button.eOwner == OWNER_PLAIN && Context.bGameplay && Owns(i, Context)) {
            // Held from a menu into gameplay: its plain meaning would be wrong here.
            Button.eOwner = OWNER_DEAD;
        } else if (bDown && Button.eOwner == OWNER_MODERN && !Button.bDone) {
            Hold(i, Context, lNowMs, pOut);
        }
    }
    if (eInventory == INVENTORY_OPENING) {
        if (Context.bInventoryOpen)
            eInventory = INVENTORY_OPEN;
        else if (!Context.bGameplay || lNowMs - lInventoryMs >= INVENTORY_TIMEOUT_MS)
            eInventory = INVENTORY_IDLE;
    } else if (eInventory == INVENTORY_OPEN && !Context.bInventoryOpen) {
        eInventory = INVENTORY_IDLE;
    }
    if (eCancel != CANCEL_NONE) {
        const bool bOpen = eCancel == CANCEL_INVENTORY ? Context.bInventoryOpen : (Context.bListOpen || Context.bContainerOpen);
        if (!bOpen) {
            eCancel = CANCEL_NONE;
        } else if (lNowMs - lCancelMs >= CANCEL_RETRY_MS) {
            pOut->lRequests |= INPUT_MODERN_CANCEL;
            lCancelMs = lNowMs;
        }
    }
    // The plain mapping's presses, the layout's held targets and its pulses.
    for (int32 i = 0; i < PAD_BUTTON_COUNT; i++) {
        int32 lSlot = i;
        if (i == PAD_RIGHT1)
            lSlot = PAD_RIGHT2;
        else if (i == PAD_RIGHT2)
            lSlot = PAD_RIGHT1;
        if (aButtons[lSlot].bDown && aButtons[lSlot].eOwner == OWNER_PLAIN)
            pOut->abPad[i] = true;
        const SButton &Button = aButtons[i];
        if (Button.bDown && Button.eOwner == OWNER_MODERN && Button.lTarget >= 0)
            pOut->abPad[Button.lTarget] = true;
        abPulseDown[i] = PulseDown(i, lNowMs);
        if (abPulseDown[i])
            pOut->abPad[i] = true;
    }
    if (eInventory != INVENTORY_IDLE)
        pOut->abPad[PAD_SQUARE] = true;
    if (eCancel != CANCEL_NONE && lCancelHold >= 0)
        pOut->abPad[lCancelHold] = true;
    if (bCrouch)
        pOut->abPad[PAD_LEFT1] = true;
    if (Context.bThrowing && !bWasThrowing)
        lThrowingMs = lNowMs;
    bWasThrowing = Context.bThrowing;
    const bool bCharged = Context.bThrowing && lNowMs - lThrowingMs >= THROW_CHARGE_MS;
    if (eThrow == THROW_LETGO && lNowMs - lThrowMs >= THROW_MIN_MS &&
        (!bThrowWait || bCharged || !Context.bThrowable || lNowMs - lThrowMs >= THROW_WAIT_MS))
        eThrow = THROW_IDLE;
    if (eThrow != THROW_IDLE)
        pOut->abPad[PAD_LEFTSTICK] = true;
    if (PulseDown(PAD_LEFT2, lNowMs))
        pOut->abPad[PAD_RIGHT2] = false;
    const SButton &Aim = aButtons[PAD_LEFT2];
    const SButton &Instinct = aButtons[PAD_RIGHT1];
    pOut->bFocus = Context.bGameplay && Aim.bDown && Aim.eOwner == OWNER_MODERN;
    pOut->bInstinct = Context.bGameplay && Instinct.bDown && Instinct.eOwner == OWNER_MODERN && Instinct.bDone;
    pOut->bWalk = Context.bGameplay;
    pOut->bSprint = Context.bGameplay && aButtons[PAD_LEFT1].bDown;
}

// The modern layout's left stick in gameplay, raw (before the dead zone): no
// further than a walk (the pad runs past 0.6 after the dead zone,
// ZHitman3ControlConsole::GetMovementSpeedPrc), or with LB a run at any tilt.
inline void ModernPadShapeStick(float *pfX, float *pfY, bool bSprint, float fDeadZone)
{
    const float fLength = SDL_sqrtf(*pfX * *pfX + *pfY * *pfY);
    if (fLength <= fDeadZone || fLength <= 0.0f)
        return;
    const float fWalk = fDeadZone + 0.58f * (1.0f - fDeadZone);
    const float fTarget = bSprint ? SDL_max(fLength, 1.0f) : SDL_min(fLength, fWalk);
    *pfX *= fTarget / fLength;
    *pfY *= fTarget / fLength;
}

#endif
