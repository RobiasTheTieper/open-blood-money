#include "engine/system/_sdl/frameticks.h"
#include "openblood/frameclock.h"
#include "openblood/framedelta.h"
#include <stdio.h>
#include <stdlib.h>

static bool CheckCoefficients(const float *seconds, int count, float frames)
{
    float velocity = 1.0f;
    float amplitude = 0.0f;
    unsigned turns = 0;
    unsigned short phase = 0;
    for (int i = 0; i < count; ++i) {
        const float step = seconds[i] * 30.0f;
        velocity *= FrameDecay(0.99f, step);
        amplitude += (1.0f - amplitude) * FrameBlend(0.1f, step);
        turns += AdvanceFramePhase(phase, step);
    }
    return fabsf(velocity - powf(0.99f, frames)) < 2e-5f
        && fabsf(amplitude - (1.0f - powf(0.9f, frames))) < 2e-5f
        && fabsf(turns + phase / 65536.0f - frames) <= count / 131072.0f;
}

int main()
{
    // Both the input frame and dispatch frame count toward the draw.
    // 8 + 26 ticks leaves the same delay as 17 + 17.
    if (WeaponRevealDelay(100, 100 + 8 + 26) != 34.0f / 1024
        || WeaponRevealDelay(100, 100 + 17 + 17) != 34.0f / 1024
        || WeaponRevealDelay(100, 117) != 51.0f / 1024
        || WeaponRevealDelay(100, 168) != 0 || WeaponRevealDelay(100, 300) != 0
        || WeaponRevealDelay(-1, 0) != 0 || WeaponRevealDelay(100, 0) != 0)
        return 1;

    if (FrameDecay(0.99f, 1) != 0.99f || FrameBlend(0.1f, 1) != 0.1f
        || FrameDecay(0.99f, 0) != 1.0f || FrameBlend(0.1f, 0) != 0.0f)
        return 1;
    const float uneven[] = {1.0f / 120, 1.0f / 40, 0.0f, 1.0f / 15};
    if (!CheckCoefficients(uneven, 4, 3.0f))
        return 1;

    const int rates[] = { 30, 43, 44, 45, 50, 59, 60, 75, 90, 120, 144, 165, 240 };
    for (int rate : rates) {
        float seconds[240];
        for (int i = 0; i < rate; ++i)
            seconds[i] = 1.0f / rate;
        if (!CheckCoefficients(seconds, rate, 30.0f)) {
            fprintf(stderr, "Frame coefficients drifted at %d Hz\n", rate);
            return 1;
        }
        FrameTicks clock;
        int elapsed = 0;
        for (int frame = 1; frame <= 60 * rate; ++frame) {
            elapsed += clock.Advance(1.0f / rate);
            int expected = frame * 1024 / rate;
            if (elapsed < expected - 1 || elapsed > expected + 1) {
                fprintf(stderr, "%d Hz, frame %d: got %d ticks, expected %d\n",
                    rate, frame, elapsed, expected);
                return 1;
            }
        }
    }

    for (int rate : rates) {
        GameplayCadence cadence;
        FrameTicks clock;
        int elapsed = 0;
        int scheduled = 0;
        int ticks = 0;
        bool start = true;
        for (int frame = 0; frame < 60 * rate; ++frame) {
            cadence.Advance(1.0f / rate, rate == 30);
            elapsed += clock.Advance(1.0f / rate);
            const int boundary = elapsed + clock.Offset(cadence.BoundaryOffset());
            if (cadence.startsFrame)
                scheduled = boundary;
            ticks += cadence.endsFrame;
            if (cadence.endsFrame && (abs(boundary - scheduled) > 1
                    || abs(boundary - ticks * 1024 / 30) > 1)) {
                fprintf(stderr, "%d Hz, interval %d: scheduled %d, vision %d\n",
                    rate, ticks, scheduled, boundary);
                return 1;
            }
            if (cadence.startsFrame != start || ticks != (frame + 1) * 30 / rate) {
                fprintf(stderr, "Bad gameplay interval at %d Hz, frame %d\n", rate, frame);
                return 1;
            }
            start = cadence.endsFrame;
        }
    }
    GameplayCadence cadence;
    cadence.Advance(0.010f, false);
    cadence.Advance(0.025f, false);
    if (cadence.startsFrame || !cadence.endsFrame)
        return 1;
    cadence.Advance(0.100f, false);
    if (!cadence.startsFrame || !cadence.endsFrame)
        return 1;
    cadence.Advance(0.010f, false);
    if (!cadence.startsFrame || cadence.endsFrame)
        return 1;
    cadence.Advance(0.028f, true);
    if (!cadence.startsFrame || !cadence.endsFrame || cadence.BoundaryOffset() != 0.0)
        return 1;

    // Two uneven frames at half speed still refer to the same scaled tick.
    FrameTicks scaled;
    cadence.Advance(0.020f, false);
    int current = scaled.Advance(0.010f);
    if (current + scaled.Offset(0.5 * cadence.BoundaryOffset()) != 17)
        return 1;
    cadence.Advance(0.016f, false);
    current += scaled.Advance(0.008f);
    if (current + scaled.Offset(0.5 * cadence.BoundaryOffset()) != 17
        || scaled.Offset(0.0) != 0)
        return 1;

    // A guard can appear in the middle of a group and leave again.
    PathClock path;
    path.Advance(8, false, false);
    if (path.step != 0)
        return 1;
    path.Advance(9, true, false);
    if (path.step != 17)
        return 1;
    path.Advance(8, true, false);
    if (path.step != 8)
        return 1;
    path.Advance(9, false, true);
    if (path.step != 9 || path.pending != 0)
        return 1;
    for (int i = 1; i <= 4; ++i) {
        path.Advance(8, false, i == 4);
        if (path.step != (i == 4 ? 32 : 0))
            return 1;
    }

    PathClock spawn;
    spawn.Advance(8, false, false, true);
    if (spawn.step != 8)
        return 1;
    spawn.Advance(9, false, false);
    spawn.Advance(17, false, true);
    if (spawn.step != 0)
        return 1;
    spawn.Advance(34, false, true);
    if (spawn.step != 34)
        return 1;
    spawn.Advance(8, false, false, true);
    spawn.Advance(9, true, false);
    if (spawn.step != 9)
        return 1;

    if (!FrameDeadlineReached(0, 0) || FrameDeadlineReached(0, 0.0005f)
        || FrameDeadlineReached(101.0f / 1024, 0.1f)
        || !FrameDeadlineReached(102.0f / 1024, 0.1f)
        || !FrameDeadlineReached(103.0f / 1024, 0.1f)
        || FrameDeadlineReached(511.0f / 1024, 0.5f))
        return 1;

    // Fractional ticks survive pauses and changes in playback speed.
    FrameTicks clock;
    if (clock.Advance(0.75f / 1024) != 0 || clock.Advance(0) != 0 ||
        clock.Advance(0.25f / 1024) != 1)
        return 1;
    clock.Advance(0.75f / 1024);
    clock = FrameTicks();
    return clock.Advance(0.25f / 1024) != 0;
}
