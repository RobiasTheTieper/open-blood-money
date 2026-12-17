#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_ABS_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_ABS_H

inline float ZAbs(float fVal)
{
    return __builtin_fabsf(fVal);
}

#endif
