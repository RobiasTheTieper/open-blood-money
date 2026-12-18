#ifndef OPENBLOOD_FRAME_DELTA_H
#define OPENBLOOD_FRAME_DELTA_H

#include <math.h>

// Convert the original per-frame coefficients using the elapsed time in
// units of 1/30 s. Keep the original literals for a full reference frame.
inline float FrameDecay(float retention, float frames)
{
    return frames == 1.0f ? retention : powf(retention, frames);
}

inline float FrameBlend(float weight, float frames)
{
    if (frames == 1.0f)
        return weight;
    return 1.0f - FrameDecay(1.0f - weight, frames);
}

// Discrete choices (e.g. picking a random direction) need the same number
// of draws per second even when an actor skips some updates. Keep the
// fractional part in two bytes of the actor's existing padding.
inline unsigned AdvanceFramePhase(unsigned short &phase, float frames)
{
    const unsigned elapsed = phase + static_cast<unsigned>(frames * 65536.0f + 0.5f);
    phase = static_cast<unsigned short>(elapsed & 0xffffu);
    return elapsed >> 16;
}

float PS2FrameFraction();
float PS2FrameDecay(float factor);
float PS2FrameLerp(float weight);

#endif
