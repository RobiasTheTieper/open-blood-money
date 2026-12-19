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

// Convert a gameplay delta (seconds) into 1/30 s reference frames, keeping the
// exact literal 1.0 step when running at the original 30 fps cap.
inline float ScaledPS2Frames(float dt, bool originalRate)
{
    return originalRate ? 1.0f : dt * 30.0f;
}

// Steam build 251797 at 144 Hz launched coins, syringes and pistols at about
// 3100 units/s. The original additive 0.125 displacement gives 3120
// (65 * (30 + 0.125 * 144)). Keep that speed independent of render dt.
enum { SmallThrowReferenceRate = 144 };

const float SmallThrowStep = 1.0f / SmallThrowReferenceRate;

// Integrate the rotating collision mesh in equal intervals. Carry the
// fractional step on the body across short or uneven gameplay updates.
inline int SmallThrowSteps(unsigned short &phase, int ticks)
{
    const int total = phase + ticks * SmallThrowReferenceRate;
    phase = static_cast<unsigned short>(total % 1024);
    return total / 1024;
}

inline float SmallThrowForceAdjust()
{
    return SmallThrowStep * (30.0f + 0.125f * SmallThrowReferenceRate);
}

// ZHitmanActionThrowItem computes a 1-frame Verlet displacement. At 30 fps
// dt * 30 + 0.125 = 1.125 (velocity 33.75/s). Scale proportionally with dt
// above 30 fps so thrown items match 30 fps velocity and range.
inline float ThrowForceAdjust(float dt, bool originalRate)
{
    return originalRate ? dt * 30.0f + 0.125f : dt * 33.75f;
}

inline float ContactFriction(float friction, float normalDisplacement, float dt, float gravity)
{
    if (dt <= 0.0f)
        return 0.0f;
    // Compare normal speed with the velocity gained over two reference
    // gravity steps. MoveRigidBody scales gravity by 4/3. Using dt twice
    // would classify the same slide as an impact on shorter steps.
    const float impactSpeed = 2.0f * gravity * 1.333333f / 30.0f;
    if (normalDisplacement > impactSpeed * dt || friction <= 0.0f || friction >= 1.0f)
        return friction;
    return FrameBlend(friction, dt * 30.0f);
}

// Per-frame fraction of a 0.5-decaying recoil kick so the sum across any
// subdivision of a 1/30 s frame equals the single 30 fps kick.
inline float RecoilStepScale(float frames)
{
    return frames * FrameDecayMean(0.5f, frames);
}

// Ragdoll water drag retained 0.9 per substep at 30 fps with 2 substeps
// (0.9^2 per 1/30 s). Keep the same drag per second for any dt and substep count.
inline float RagdollWaterRetention(float dt, int subSteps, bool originalRate)
{
    if (originalRate && subSteps == 2)
        return 0.9f;
    return powf(0.9f, dt * 60.0f / static_cast<float>(subSteps));
}

bool PS2FrameRate();
float PS2FrameFraction();
float PS2FrameDecay(float factor);
float PS2FrameLerp(float weight);

#endif
