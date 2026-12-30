// The motion sensors of gyro aim (gyroaimsdl.h). They run only while the setting
// is on, so nobody else's controller or phone spends power on them.
#include "engine/system/_sdl/gyroaimsdl.h"

static SGyroAngleSDL s_Angle;
// The controller whose sensor is on, or 0.
static SDL_JoystickID s_lGamepad;
// One whose sensor could not be switched on: not tried again until it reconnects.
static SDL_JoystickID s_lFailedGamepad;
// The device's own sensor, and whether it was looked for.
static SDL_Sensor *s_pDevice;
static bool s_bDeviceSought;

static void OpenDeviceSensor()
{
    if (s_pDevice || s_bDeviceSought)
        return;
    s_bDeviceSought = true;
    // Tests leave the machine's own devices alone (startupsdl.cpp).
    if (SDL_getenv("OPENBLOOD_NO_GAMEPADS"))
        return;
    if (!SDL_WasInit(SDL_INIT_SENSOR) && !SDL_InitSubSystem(SDL_INIT_SENSOR)) {
        SDL_Log("gyro aim: motion sensors unavailable: %s", SDL_GetError());
        return;
    }
    int iCount = 0;
    SDL_SensorID *pIds = SDL_GetSensors(&iCount);
    for (int i = 0; pIds && i != iCount && !s_pDevice; i++) {
        if (SDL_GetSensorTypeForID(pIds[i]) == SDL_SENSOR_GYRO)
            s_pDevice = SDL_OpenSensor(pIds[i]);
    }
    SDL_free(pIds);
    if (s_pDevice)
        SDL_Log("gyro aim: using this device's motion sensor (%s)", SDL_GetSensorName(s_pDevice));
    else
        SDL_Log("gyro aim: neither the controller nor this device has a motion sensor");
    s_Angle.Reset();
}

static void CloseDeviceSensor()
{
    if (s_pDevice) {
        SDL_CloseSensor(s_pDevice);
        s_pDevice = nullptr;
        s_Angle.Reset();
    }
    s_bDeviceSought = false;
}

void GyroAimUpdate(SDL_Gamepad *pGamepad, bool bOn)
{
    const SDL_JoystickID lId = pGamepad ? SDL_GetGamepadID(pGamepad) : 0;
    const bool bHas = bOn && lId && lId != s_lFailedGamepad && SDL_GamepadHasSensor(pGamepad, SDL_SENSOR_GYRO);
    // Quitting to the launcher closes the controller, which switches it off.
    if (s_lGamepad && (!bHas || lId != s_lGamepad || !SDL_GamepadSensorEnabled(pGamepad, SDL_SENSOR_GYRO))) {
        if (SDL_Gamepad *pOld = SDL_GetGamepadFromID(s_lGamepad))
            SDL_SetGamepadSensorEnabled(pOld, SDL_SENSOR_GYRO, false);
        s_lGamepad = 0;
        s_Angle.Reset();
    }
    if (bHas && !s_lGamepad) {
        if (SDL_SetGamepadSensorEnabled(pGamepad, SDL_SENSOR_GYRO, true)) {
            SDL_Log("gyro aim: using the controller's motion sensor (%s)", SDL_GetGamepadName(pGamepad));
            CloseDeviceSensor();
            s_lGamepad = lId;
            s_Angle.Reset();
        } else {
            SDL_Log("gyro aim: the controller's motion sensor did not start: %s", SDL_GetError());
            s_lFailedGamepad = lId;
        }
    }
    if (bOn && !s_lGamepad)
        OpenDeviceSensor();
    else
        CloseDeviceSensor();
}

bool GyroAimHandleEvent(const SDL_Event &Event)
{
    if (Event.type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE) {
        const SDL_GamepadSensorEvent &Sample = Event.gsensor;
        if (Sample.sensor == SDL_SENSOR_GYRO && s_lGamepad && Sample.which == s_lGamepad)
            s_Angle.Sample(Sample.data, Sample.sensor_timestamp ? Sample.sensor_timestamp : Sample.timestamp);
        return true;
    }
    if (Event.type == SDL_EVENT_SENSOR_UPDATE) {
        const SDL_SensorEvent &Sample = Event.sensor;
        if (s_pDevice && Sample.which == SDL_GetSensorID(s_pDevice))
            s_Angle.Sample(Sample.data, Sample.sensor_timestamp ? Sample.sensor_timestamp : Sample.timestamp);
        return true;
    }
    return false;
}

bool GyroAimSensing()
{
    return (s_lGamepad || s_pDevice) && s_Angle.bSenses;
}

void GyroAimTake(SDL_Window *pWindow, float *pfYaw, float *pfPitch)
{
    float afAngle[3];
    s_Angle.Take(afAngle);
    float fRight = afAngle[0];
    float fUp = afAngle[1];
    if (s_pDevice) {
        const SDL_DisplayID lDisplay = pWindow ? SDL_GetDisplayForWindow(pWindow) : SDL_GetPrimaryDisplay();
        GyroScreenAngle(afAngle, SDL_GetNaturalDisplayOrientation(lDisplay), SDL_GetCurrentDisplayOrientation(lDisplay), &fRight, &fUp);
    }
    // Turning left is positive about the up axis.
    *pfYaw = -fUp;
    *pfPitch = fRight;
}
