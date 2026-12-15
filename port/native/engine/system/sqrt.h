#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_SQRT_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_SQRT_H

inline float ZSqrt(float value) {
    return __builtin_sqrtf(value);
}

#endif
