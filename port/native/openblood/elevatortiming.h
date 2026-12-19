#ifndef OPENBLOOD_ELEVATOR_TIMING_H
#define OPENBLOOD_ELEVATOR_TIMING_H

#include "openblood/frameclock.h"

// Elevator proximity uses a byte in 1/128 s units. Difference the two
// clock readings so partial units carry across frames, even in slow motion.
inline int ElevatorTimerTicks(int previousTick, int currentTick)
{
    const int ticksPerUnit = 1024 / 128;
    if (previousTick < 0 || currentTick <= previousTick)
        return 0;
    return currentTick / ticksPerUnit - previousTick / ticksPerUnit;
}

// The hatch action receives the first of its three updates as it starts.
// A stationary car stays paused until the action terminates.
inline bool ElevatorHatchReady(int startTick, int currentTick)
{
    return startTick >= 0 && currentTick >= startTick && currentTick - startTick >= 2 * 1024 / 30;
}

struct ElevatorStep {
    float distance;
    bool slowing;
    bool arrived;
};

// The car travels at 100 times the level speed until it enters the
// approach zone, then at 30 times that speed. Split the crossing step
// at the boundary and spend the remaining time at the approach speed.
inline ElevatorStep AdvanceElevator(float remaining, float approach, float speed, float dt)
{
    if (speed <= 0.0f || dt <= 0.0f)
        return { 0.0f, false, false };
    const float cruise = speed * 100.0f;
    const float slow = speed * 30.0f;
    const float slowDistance = approach <= 0.0f ? 0.0f : (approach < remaining ? approach : remaining);
    const float fastDistance = remaining - slowDistance;
    const float fastTime = fastDistance / cruise;
    // A sub-tick remainder must not defer opening the doors by a frame.
    if (FrameDeadlineReached(dt, fastTime + slowDistance / slow))
        return { remaining, false, true };
    if (dt <= fastTime)
        return { cruise * dt, false, false };
    return { fastDistance + slow * (dt - fastTime), true, false };
}

#endif
