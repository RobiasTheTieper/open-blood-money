#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_GYROAIMSDL_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_GYROAIMSDL_H

#include "openblood/engine_types.h"
#include <SDL3/SDL.h>

// Gyro aim (openblood.reprisal_aim "gyro"; docs/guide/enhancements.md): the
// motion sensors that turn the view while 47 aims. A controller's own sensor
// serves it, or, with the touch controls or a controller that has none, that of
// the phone, tablet or handheld the game runs on. sysinputsdl.cpp decides when
// 47 aims and applies the settings; movementoverridesdl.cpp turns the view.

// The angle a gyroscope has turned through, from its rates (rad/s) in SDL's axes:
// X to the right (positive tilts up), Y up (positive turns left), Z to the player.
// Every sample counts for the time since the one before, so the angle does not
// depend on the frame rate or on when a frame reads it. A sensor lying still
// still reports a small rate, which would turn the view: whenever the rates stay
// level for a second, as no hand holds them, that rate becomes the zero.
struct SGyroAngleSDL {
    enum {
        BLOCK_NS = 50000000,
        // A longer gap is a sensor that stopped, not one turning steadily.
        GAP_NS = 100000000,
        STILL_BLOCKS = 20
    };
    // How level a second's 50 ms means must be, and the most a zero can be off:
    // about 0.4 and 3 degrees a second.
    static float StillRange() { return 0.007f; }
    static float ZeroMax() { return 0.052f; }

    // Radians since the last Take, about the sensor's own axes.
    float afAngle[3];
    float afZero[3];
    uint64 lLastNs;
    bool bSampled;
    // A rate other than 0 has come, as a real sensor's soon does.
    bool bSenses;
    // The block being summed, and the level blocks before it.
    float afBlock[3];
    uint64 lBlockNs;
    int32 lBlocks;
    float afSum[3];
    float afMin[3];
    float afMax[3];

    void Reset() { SDL_zerop(this); }

    void Sample(const float *pfRates, uint64 lNs)
    {
        // A browser reports the motion of a device without a gyroscope as well,
        // with no rates or with zeros.
        for (int32 i = 0; i != 3; i++) {
            if (SDL_isnanf(pfRates[i]) || SDL_isinff(pfRates[i]))
                return;
            bSenses = bSenses || pfRates[i] != 0.0f;
        }
        const uint64 lStep = bSampled && lNs > lLastNs ? lNs - lLastNs : 0;
        bSampled = true;
        lLastNs = lNs;
        if (!lStep)
            return;
        if (lStep > GAP_NS) {
            lBlockNs = 0;
            SDL_zeroa(afBlock);
            lBlocks = 0;
            return;
        }
        const float fSeconds = static_cast<float>(lStep) * 1e-9f;
        for (int32 i = 0; i != 3; i++) {
            afAngle[i] += (pfRates[i] - afZero[i]) * fSeconds;
            afBlock[i] += pfRates[i] * fSeconds;
        }
        lBlockNs += lStep;
        if (lBlockNs >= BLOCK_NS)
            EndBlock();
    }

    void EndBlock()
    {
        const float fSeconds = static_cast<float>(lBlockNs) * 1e-9f;
        bool bLevel = true;
        float afMean[3];
        for (int32 i = 0; i != 3; i++) {
            afMean[i] = afBlock[i] / fSeconds;
            const float fMin = lBlocks ? SDL_min(afMin[i], afMean[i]) : afMean[i];
            const float fMax = lBlocks ? SDL_max(afMax[i], afMean[i]) : afMean[i];
            bLevel = bLevel && fMax - fMin <= StillRange() && SDL_fabsf(afMean[i]) <= ZeroMax();
        }
        // A block out of line starts the second again.
        if (!bLevel)
            lBlocks = 0;
        for (int32 i = 0; i != 3; i++) {
            afMin[i] = lBlocks ? SDL_min(afMin[i], afMean[i]) : afMean[i];
            afMax[i] = lBlocks ? SDL_max(afMax[i], afMean[i]) : afMean[i];
            afSum[i] = lBlocks ? afSum[i] + afMean[i] : afMean[i];
        }
        if (++lBlocks == STILL_BLOCKS) {
            for (int32 i = 0; i != 3; i++)
                afZero[i] = afSum[i] / STILL_BLOCKS;
            lBlocks = 0;
        }
        lBlockNs = 0;
        SDL_zeroa(afBlock);
    }

    void Take(float *pfAngle)
    {
        for (int32 i = 0; i != 3; i++) {
            pfAngle[i] = afAngle[i];
            afAngle[i] = 0.0f;
        }
    }
};

// The angle about the screen's right and up axes from that about the axes of the
// device the screen is part of. Those stay with the device's natural orientation
// (upright on a phone, sideways on some handhelds) however it is held.
inline void GyroScreenAngle(const float *pfAngle, SDL_DisplayOrientation Natural, SDL_DisplayOrientation Current, float *pfRight, float *pfUp)
{
    // Quarter turns to the left from upright. SDL's LANDSCAPE has the upright
    // screen's right side up.
    static const int32 s_alTurns[] = { 0, 1, 3, 0, 2 };
    // A browser does not name its natural orientation; a phone's is upright.
    if (Natural == SDL_ORIENTATION_UNKNOWN)
        Natural = SDL_ORIENTATION_PORTRAIT;
    if (Current == SDL_ORIENTATION_UNKNOWN)
        Current = Natural;
    switch ((s_alTurns[Current] - s_alTurns[Natural]) & 3) {
    case 0:
        *pfRight = pfAngle[0];
        *pfUp = pfAngle[1];
        break;
    case 1:
        *pfRight = -pfAngle[1];
        *pfUp = pfAngle[0];
        break;
    case 2:
        *pfRight = -pfAngle[0];
        *pfUp = -pfAngle[1];
        break;
    default:
        *pfRight = pfAngle[1];
        *pfUp = -pfAngle[0];
        break;
    }
}

// Once a game frame: switches the sensor gyro aim needs on and the others off.
// pGamepad is the controller in use, or null with the touch controls.
void GyroAimUpdate(SDL_Gamepad *pGamepad, bool bOn);
// A sensor's sample; true when the event was one.
bool GyroAimHandleEvent(const SDL_Event &Event);
// The sensor in use has reported a turn since it was switched on.
bool GyroAimSensing();
// The turn since the last call, in radians: right and up are positive.
void GyroAimTake(SDL_Window *pWindow, float *pfYaw, float *pfPitch);

#endif
