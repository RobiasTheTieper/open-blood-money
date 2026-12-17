#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_DOT_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_DOT_H

inline float ZDot(const float *v0, const float *v1)
{
    return v0[0] * v1[0] + v0[1] * v1[1] + v0[2] * v1[2];
}

inline void ZDot(float &fResult, const float *v0, const float *v1)
{
    fResult = v0[0] * v1[0] + v0[1] * v1[1] + v0[2] * v1[2];
}

#endif
