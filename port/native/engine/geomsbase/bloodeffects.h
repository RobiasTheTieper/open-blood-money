#pragma once

#include "openblood/engine_types.h"
#include <math.h>

// Uses the current settings even during paused scene restoration.
bool BloodEffectsVisible();
uint32 BloodSplatterLimit();

static const float BoneMarkDepth = 10.0f;
static const float BloodSplatterDepth = 2.0f;

inline bool BloodProjectionOnSurface(const float *hit, const float *center, float tolerance)
{
    const float x = center[0] - hit[0];
    const float y = center[1] - hit[1];
    const float z = center[2] - hit[2];
    return x * x + y * y + z * z <= tolerance * tolerance;
}

// Restoring the saved positions can compact the trail slots. Keep guard evidence
// associated with the new slots, including the case where a surface is missing.
void RemapBloodTrailDecals(const int *indices, uint32 count);

// Only geometry that was drawable when the projection was built has UVs.
// A real primitive that subsequently became hidden still owns its range.
template <class Control>
inline uint32 BloodMarkTriangles(Control *control, uint32 prim, bool visible, float *&uv)
{
    if (!prim || !uv)
        return 0;
    const uint32 count = control->GetActiveNrTriangles(prim);
    if (visible)
        return count;
    uv += count * 6;
    return 0;
}

// PC 0x4f6090 applies one decay step per 1/60 s of game time.
inline float BloodSlideMultiplier(float deltaSeconds)
{
    return powf(0.99f, deltaSeconds * 60.0f);
}

// A cosmetic rotation must not consume a gameplay random number.
inline float BoneMarkAngle(uint32 frame, uint32 bone, uint32 prim)
{
    uint32 hash = frame * 0x9e3779b9u ^ bone * 0x85ebca6bu ^ prim;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    return (hash >> 8) * (6.2831853f / 16777216.0f);
}
