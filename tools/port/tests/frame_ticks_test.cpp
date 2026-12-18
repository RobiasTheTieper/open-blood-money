#include "engine/system/_sdl/frameticks.h"
#include <stdio.h>

int main()
{
    const int rates[] = { 30, 60, 90, 120, 144, 165, 240 };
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

    // Fractional ticks survive pauses and changes in playback speed.
    FrameTicks clock;
    if (clock.Advance(0.75f / 1024) != 0 || clock.Advance(0) != 0 ||
        clock.Advance(0.25f / 1024) != 1)
        return 1;
    clock.Advance(0.75f / 1024);
    clock = FrameTicks();
    return clock.Advance(0.25f / 1024) != 0;
}
