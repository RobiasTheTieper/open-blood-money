// Unit tests for gyro aim's sensors (gyroaimsdl.h): the angle summed from a
// gyroscope's rates and its zero, the screen's axes on a turned phone, and the
// controller's sensor through SDL, with a virtual controller.

#include "engine/system/_sdl/gyroaimsdl.h"
#include <SDL3/SDL.h>

static int32 s_lChecks = 0;
static int32 s_lFailures = 0;

#define CHECK(expr) \
    do { \
        s_lChecks++; \
        if (!(expr)) { \
            s_lFailures++; \
            SDL_Log("FAIL %s:%d: %s", __FILE__, __LINE__, #expr); \
        } \
    } while (0)

static const float DEG = SDL_PI_F / 180.0f;
static const uint64 MS = 1000000;

static bool Near(float fValue, float fWanted, float fWithin) {
    if (SDL_fabsf(fValue - fWanted) <= fWithin)
        return true;
    SDL_Log("  %.5f, wanted %.5f", fValue, fWanted);
    return false;
}

// Noise between -1 and 1, the same every run.
static float Noise() {
    static uint32 s_lSeed = 12345;
    s_lSeed = s_lSeed * 1664525u + 1013904223u;
    return static_cast<float>(s_lSeed >> 16) / 32767.5f - 1.0f;
}

struct SSensor {
    SGyroAngleSDL Angle;
    uint64 lNs;

    SSensor() {
        Angle.Reset();
        lNs = 5000 * MS;
    }
    void Step(float fX, float fY, float fZ, uint64 lStep) {
        lNs += lStep;
        const float afRates[3] = { fX * DEG, fY * DEG, fZ * DEG };
        Angle.Sample(afRates, lNs);
    }
    // Degrees about one axis since the last call.
    float Turned(int32 lAxis) {
        float afAngle[3];
        Angle.Take(afAngle);
        return afAngle[lAxis] / DEG;
    }
};

static void TestAngle() {
    // 90 degrees a second for a second is 90 degrees, at any rate of samples.
    static const uint64 s_alSteps[] = { MS, 4 * MS, 16 * MS };
    for (uint32 s = 0; s != SDL_arraysize(s_alSteps); s++) {
        SSensor Sensor;
        Sensor.Step(0.0f, 90.0f, 0.0f, MS);
        CHECK(Sensor.Turned(1) == 0.0f);
        const uint64 lSteps = 1000 * MS / s_alSteps[s];
        for (uint64 i = 0; i != lSteps; i++)
            Sensor.Step(0.0f, 90.0f, 0.0f, s_alSteps[s]);
        CHECK(Near(Sensor.Turned(1), 90.0f * static_cast<float>(lSteps * s_alSteps[s]) * 1e-9f, 0.05f));
    }
    // The sum does not depend on when it is read, and reading it clears it.
    SSensor Sensor;
    Sensor.Step(40.0f, 0.0f, 0.0f, MS);
    float fSum = 0.0f;
    for (int32 i = 0; i != 250; i++) {
        Sensor.Step(40.0f, 0.0f, 0.0f, 4 * MS);
        if (i % 7 == 0)
            fSum += Sensor.Turned(0);
    }
    fSum += Sensor.Turned(0);
    CHECK(Near(fSum, 40.0f, 0.02f));
    CHECK(Sensor.Turned(0) == 0.0f);
    // A sensor that stopped does not turn the view when it starts again, nor does
    // a time that repeats or goes back.
    Sensor.Step(40.0f, 0.0f, 0.0f, 3000 * MS);
    CHECK(Sensor.Turned(0) == 0.0f);
    Sensor.Step(40.0f, 0.0f, 0.0f, 0);
    Sensor.lNs -= 50 * MS;
    Sensor.Step(40.0f, 0.0f, 0.0f, 0);
    CHECK(Sensor.Turned(0) == 0.0f);
    Sensor.Step(40.0f, 0.0f, 0.0f, 10 * MS);
    CHECK(Near(Sensor.Turned(0), 0.4f, 0.001f));
}

static void TestZero() {
    // Lying still, 1.2 degrees a second off and noisy: it drifts for the first
    // second and then holds.
    SSensor Sensor;
    for (int32 i = 0; i != 275; i++)
        Sensor.Step(-0.5f + 0.4f * Noise(), 1.2f + 0.4f * Noise(), 0.4f * Noise(), 4 * MS);
    Sensor.Turned(1);
    for (int32 i = 0; i != 2500; i++)
        Sensor.Step(-0.5f + 0.4f * Noise(), 1.2f + 0.4f * Noise(), 0.4f * Noise(), 4 * MS);
    float afAngle[3];
    Sensor.Angle.Take(afAngle);
    CHECK(Near(afAngle[0] / DEG, 0.0f, 0.5f));
    CHECK(Near(afAngle[1] / DEG, 0.0f, 0.5f));
    // Its zero is taken from what it reports next.
    for (int32 i = 0; i != 250; i++)
        Sensor.Step(-0.5f, 21.2f, 0.0f, 4 * MS);
    CHECK(Near(Sensor.Turned(1), 20.0f, 0.2f));

    // A slow aim by hand is not taken for a zero: 2 degrees a second with a
    // hand's shake, for 20 seconds.
    SSensor Hand;
    Hand.Step(0.0f, 2.0f, 0.0f, 4 * MS);
    for (int32 i = 0; i != 5000; i++) {
        const float fT = static_cast<float>(i) * 0.004f;
        Hand.Step(0.5f * SDL_sinf(fT * 23.0f), 2.0f + 0.6f * SDL_sinf(fT * 19.0f), 0.0f, 4 * MS);
    }
    CHECK(Near(Hand.Turned(1), 40.0f, 0.5f));
    // Nor is a steady turn faster than any zero.
    SSensor Fast;
    Fast.Step(0.0f, 5.0f, 0.0f, 4 * MS);
    for (int32 i = 0; i != 2500; i++)
        Fast.Step(0.0f, 5.0f, 0.0f, 4 * MS);
    CHECK(Near(Fast.Turned(1), 50.0f, 0.05f));
}

static void TestNoSensor() {
    // What a browser reports on a device without a gyroscope: zeros, or no numbers.
    const float fNaN = SDL_sqrtf(-1.0f);
    SSensor Sensor;
    for (int32 i = 0; i != 100; i++)
        Sensor.Step(0.0f, 0.0f, 0.0f, 16 * MS);
    CHECK(!Sensor.Angle.bSenses);
    for (int32 i = 0; i != 100; i++)
        Sensor.Step(fNaN, fNaN, fNaN, 16 * MS);
    CHECK(!Sensor.Angle.bSenses);
    CHECK(Sensor.Turned(0) == 0.0f && Sensor.Turned(1) == 0.0f);
    // A bad sample among good ones costs nothing but itself.
    for (int32 i = 0; i != 100; i++)
        Sensor.Step(0.0f, i == 50 ? fNaN : 30.0f, 0.0f, 16 * MS);
    CHECK(Sensor.Angle.bSenses);
    CHECK(Near(Sensor.Turned(1), 30.0f * 1.584f, 0.6f));
}

static void TestScreen() {
    // A device turned to the left by an angle: the screen's right and up, seen
    // from the device.
    static const SDL_DisplayOrientation s_aeTurned[] = { SDL_ORIENTATION_PORTRAIT, SDL_ORIENTATION_LANDSCAPE, SDL_ORIENTATION_PORTRAIT_FLIPPED,
        SDL_ORIENTATION_LANDSCAPE_FLIPPED };
    const float afAngle[3] = { 0.3f, -0.7f, 5.0f };
    for (int32 n = 0; n != 4; n++) {
        for (int32 c = 0; c != 4; c++) {
            const float fTurn = static_cast<float>(c - n) * SDL_PI_F * 0.5f;
            float fRight, fUp;
            GyroScreenAngle(afAngle, s_aeTurned[n], s_aeTurned[c], &fRight, &fUp);
            CHECK(Near(fRight, afAngle[0] * SDL_cosf(fTurn) - afAngle[1] * SDL_sinf(fTurn), 1e-5f));
            CHECK(Near(fUp, afAngle[0] * SDL_sinf(fTurn) + afAngle[1] * SDL_cosf(fTurn), 1e-5f));
        }
    }
    // Unknown: as it lies, or an upright phone's.
    float fRight, fUp;
    GyroScreenAngle(afAngle, SDL_ORIENTATION_LANDSCAPE, SDL_ORIENTATION_UNKNOWN, &fRight, &fUp);
    CHECK(fRight == afAngle[0] && fUp == afAngle[1]);
    GyroScreenAngle(afAngle, SDL_ORIENTATION_UNKNOWN, SDL_ORIENTATION_LANDSCAPE, &fRight, &fUp);
    CHECK(fRight == -afAngle[1] && fUp == afAngle[0]);
}

static int32 s_lSensorsOn;

static bool SDLCALL SensorsEnabled(void *, bool bOn) {
    s_lSensorsOn = bOn;
    return true;
}

static SDL_JoystickID AttachPad(bool bSensor) {
    static const SDL_VirtualJoystickSensorDesc s_Gyro = { SDL_SENSOR_GYRO, 250.0f };
    SDL_VirtualJoystickDesc Desc;
    SDL_INIT_INTERFACE(&Desc);
    Desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    Desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    Desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    Desc.name = bSensor ? "Test pad with a gyro" : "Test pad";
    Desc.SetSensorsEnabled = SensorsEnabled;
    if (bSensor) {
        Desc.nsensors = 1;
        Desc.sensors = &s_Gyro;
    }
    return SDL_AttachVirtualJoystick(&Desc);
}

static void Pump() {
    SDL_Event Event;
    while (SDL_PollEvent(&Event))
        GyroAimHandleEvent(Event);
}

// 100 samples of 4 ms: turning left and tilting up, in degrees a second.
static void Turn(SDL_Gamepad *pGamepad, float fUp, float fLeft) {
    static uint64 s_lNs = 1000 * MS;
    for (int32 i = 0; i != 100; i++) {
        const float afRates[3] = { fUp * DEG, fLeft * DEG, 0.0f };
        s_lNs += 4 * MS;
        SDL_SendJoystickVirtualSensorData(SDL_GetGamepadJoystick(pGamepad), SDL_SENSOR_GYRO, s_lNs, afRates, 3);
        SDL_UpdateGamepads();
        Pump();
    }
}

static void TestController() {
    // No window has the focus here, and the machine's own sensors stay off.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_setenv_unsafe("OPENBLOOD_NO_GAMEPADS", "1", 1);
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        SDL_Log("FAIL SDL_Init: %s", SDL_GetError());
        s_lFailures++;
        return;
    }
    const SDL_JoystickID lGyro = AttachPad(true);
    const SDL_JoystickID lPlain = AttachPad(false);
    SDL_Gamepad *pGyro = SDL_OpenGamepad(lGyro);
    SDL_Gamepad *pPlain = SDL_OpenGamepad(lPlain);
    CHECK(pGyro && pPlain);
    if (!pGyro || !pPlain) {
        SDL_Log("%s", SDL_GetError());
        return;
    }
    CHECK(SDL_GamepadHasSensor(pGyro, SDL_SENSOR_GYRO));
    float fYaw, fPitch;

    // Off: the sensor stays off.
    GyroAimUpdate(pGyro, false);
    CHECK(!s_lSensorsOn && !GyroAimSensing());
    // On: 50 degrees a second left and 25 up for 0.4 s. The first sample only
    // starts the clock.
    GyroAimUpdate(pGyro, true);
    CHECK(s_lSensorsOn && !GyroAimSensing());
    Turn(pGyro, 25.0f, 50.0f);
    CHECK(GyroAimSensing());
    GyroAimTake(nullptr, &fYaw, &fPitch);
    CHECK(Near(fYaw / DEG, -50.0f * 0.396f, 0.1f));
    CHECK(Near(fPitch / DEG, 25.0f * 0.396f, 0.1f));
    GyroAimTake(nullptr, &fYaw, &fPitch);
    CHECK(fYaw == 0.0f && fPitch == 0.0f);
    // Every frame while it is on changes nothing.
    GyroAimUpdate(pGyro, true);
    Turn(pGyro, 0.0f, -50.0f);
    GyroAimUpdate(pGyro, true);
    GyroAimTake(nullptr, &fYaw, &fPitch);
    CHECK(Near(fYaw / DEG, 50.0f * 0.4f, 0.1f));

    // Closed and opened again, as when the player quits to the launcher and back.
    SDL_CloseGamepad(pGyro);
    pGyro = SDL_OpenGamepad(lGyro);
    CHECK(pGyro && !SDL_GamepadSensorEnabled(pGyro, SDL_SENSOR_GYRO));
    GyroAimUpdate(pGyro, true);
    CHECK(SDL_GamepadSensorEnabled(pGyro, SDL_SENSOR_GYRO));
    Turn(pGyro, 0.0f, 50.0f);
    GyroAimTake(nullptr, &fYaw, &fPitch);
    CHECK(Near(fYaw / DEG, -50.0f * 0.396f, 0.1f));

    // A controller without a sensor, and none (the touch controls): nothing senses,
    // and the first controller's sensor is off again.
    GyroAimUpdate(pPlain, true);
    CHECK(!SDL_GamepadSensorEnabled(pGyro, SDL_SENSOR_GYRO) && !GyroAimSensing());
    GyroAimUpdate(nullptr, true);
    CHECK(!GyroAimSensing());
    GyroAimUpdate(pGyro, true);
    Turn(pGyro, 0.0f, 50.0f);
    CHECK(GyroAimSensing());
    // Unplugged.
    SDL_CloseGamepad(pGyro);
    SDL_DetachVirtualJoystick(lGyro);
    Pump();
    GyroAimUpdate(nullptr, true);
    CHECK(!GyroAimSensing());
    GyroAimUpdate(nullptr, false);
    SDL_CloseGamepad(pPlain);
    SDL_Quit();
}

int main(int, char **) {
    TestAngle();
    TestZero();
    TestNoSensor();
    TestScreen();
    TestController();
    SDL_Log("gyro aim: %d checks, %d failures", s_lChecks, s_lFailures);
    return s_lFailures ? 1 : 0;
}
