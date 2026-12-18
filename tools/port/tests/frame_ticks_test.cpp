#include "engine/system/_sdl/frameticks.h"
#include "openblood/frameclock.h"
#include <stdio.h>

int main()
{
    const int rates[] = { 30, 43, 44, 50, 59, 60, 75, 90, 120, 144, 165, 240 };
    for (int rate : rates) {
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
        int ticks = 0;
        bool start = true;
        for (int frame = 0; frame < 60 * rate; ++frame) {
            cadence.Advance(1.0f / rate, rate == 30);
            ticks += cadence.endsFrame;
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
    if (!cadence.startsFrame || !cadence.endsFrame)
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
