#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_MINMAX_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_MINMAX_H

inline float ZMin(float fVal, float fLimit) {
    float fMin;
    __asm__(".set noreorder\n\tmin.s %0,%1,%2\n\t.set reorder"
        : "=&f"(fMin)
        : "f"(fVal), "f"(fLimit));
    return fMin;
}

inline float ZMax(float fVal, float fLimit) {
    float fMax;
    __asm__(".set noreorder\n\tmax.s %0,%1,%2\n\t.set reorder"
        : "=&f"(fMax)
        : "f"(fVal), "f"(fLimit));
    return fMax;
}

#define ZMinTo(fDest, fVal, fLimit) \
    __asm__(".set noreorder\n\tmin.s %0,%1,%2\n\t.set reorder" : "=f"(fDest) : "f"(fVal), "f"(fLimit))
#define ZMaxTo(fDest, fVal, fLimit) \
    __asm__(".set noreorder\n\tmax.s %0,%1,%2\n\t.set reorder" : "=f"(fDest) : "f"(fVal), "f"(fLimit))

#endif
