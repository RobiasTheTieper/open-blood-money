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

// A recoil animation plays at 25 frames/s. Without one the original
// update removed 80% of the kick in 1/30 s. Use scaled game time so
// short steps compose and slow motion affects both weapons equally.
inline float AdvanceRecoil(float remaining, int clipFrames, float seconds)
{
    if (seconds <= 0.0f)
        return remaining;
    if (clipFrames > 1) {
        const float next = remaining - seconds * 25.0f / (clipFrames - 1);
        return next > 0.0f ? next : 0.0f;
    }
    const float next = remaining * FrameDecay(0.2f, seconds * 30.0f);
    return next < 0.1f ? 0.0f : next;
}

// Mean strength of a decaying effect over a step, normalized so one
// reference frame applies the full starting value. Integrating two
// shorter steps gives the same total as integrating their sum.
inline float FrameDecayMean(float retention, float frames)
{
    if (frames <= 0.0f || frames == 1.0f || retention == 1.0f)
        return 1.0f;
    return static_cast<float>((1.0 - pow(static_cast<double>(retention), frames))
                              / ((1.0 - retention) * frames));
}

// A controller can request a change partway through the next real step.
// Integrate the pulse with that step's actual duration, including after a
// stall. An explicit multiplier change supersedes the pending pulse.
struct TimeScaleStep {
    float heldScale;
    float remaining;
    float activeSeconds;
    float pulseScale;
    float pulse;
    float retention;

    TimeScaleStep() : heldScale(0), remaining(0), activeSeconds(0), pulseScale(0), pulse(0), retention(1) {}

    float Advance(float seconds, float multiplier, float modScale, float &boundaryScale)
    {
        const float held = remaining < seconds ? remaining : seconds;
        remaining -= held;
        activeSeconds = seconds - held;
        if (pulse > 0.0f && multiplier == pulseScale) {
            const float mean = FrameDecayMean(retention, activeSeconds * 30.0f);
            multiplier += pulse * (mean - 1.0f);
        }
        pulse = 0.0f;
        const float scale = multiplier * modScale;
        boundaryScale = remaining > 0.0f ? heldScale * modScale : scale;
        return heldScale * modScale * held + scale * activeSeconds;
    }
};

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
