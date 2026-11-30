#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_SYSINPUTSDL_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_SYSINPUTSDL_H

#include "engine/system/sysinput.h"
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

#endif
