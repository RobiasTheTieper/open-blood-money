#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_ABS_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_ABS_H

inline float ZAbs(float fVal) {
    float fAbs;
    __asm__(".set noreorder\n\tabs.s %0,%1\n\t.set reorder" : "=&f"(fAbs) : "f"(fVal));
    return fAbs;
}

#endif
