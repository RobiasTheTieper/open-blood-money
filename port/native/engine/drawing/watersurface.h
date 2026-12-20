#pragma once

struct SWaterSurface {
    float x, y, z;
    float width, depth;
};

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
