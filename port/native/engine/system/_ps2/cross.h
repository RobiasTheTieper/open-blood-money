#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_CROSS_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_CROSS_H

inline void ZCross(float *pResult, const float *v0, const float *v1)
{
    pResult[0] = v0[1] * v1[2] - v0[2] * v1[1];
    pResult[1] = v0[2] * v1[0] - v0[0] * v1[2];
    pResult[2] = v0[0] * v1[1] - v0[1] * v1[0];
}

#endif
