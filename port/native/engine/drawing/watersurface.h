#pragma once

struct SWaterSurface {
    float x, y, z;
    float width, depth;
};

// The corner a patch's grid starts from (its lowest x and z). A patch turned
// half a circle about y reaches the other way from its object's position.
inline float WaterPatchStart(float position, float offset, float size, bool turned)
{
    return turned ? position - offset - size : position + offset;
}

// Whether a box (centre and half size) is a sheet lying just over the water:
// thin for its width, wholly above the surface, starting within maxGap of it,
// and over its area.
inline bool IsSheetOverWater(const SWaterSurface &water, const float *centre, const float *half, float maxGap)
{
    const float maxSlope = 0.05f;
    const float width = half[0] < half[2] ? half[0] : half[2];
    const float gap = centre[1] - half[1] - water.y;
    return half[1] <= width * maxSlope && gap > 0.0f && gap <= maxGap && centre[0] + half[0] > water.x &&
        centre[0] - half[0] < water.x + water.width && centre[2] + half[2] > water.z && centre[2] - half[2] < water.z + water.depth;
}

inline bool CrossesWaterSurface(const SWaterSurface &water, const float *start, const float *end)
{
    if ((start[1] < water.y && end[1] < water.y) || (start[1] > water.y && end[1] > water.y))
        return false;
    const float dy = end[1] - start[1];
    const float t = dy != 0.0f ? (water.y - start[1]) / dy : 1.0f;
    const float x = start[0] + t * (end[0] - start[0]);
    const float z = start[2] + t * (end[2] - start[2]);
    return x >= water.x && x <= water.x + water.width && z >= water.z && z <= water.z + water.depth;
}
