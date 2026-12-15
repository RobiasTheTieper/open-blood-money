#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_CROSS_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_CROSS_H

inline void ZCross(float *pResult, const float *v0, const float *v1) {
    __asm__(".set noreorder\n\tmula.s %8,%4\n\tmsub.s %0,%7,%5\n\tmula.s %6,%5\n\tmsub.s %1,%8,%3\n\tmula.s %7,%3\n\tmsub.s %2,%6,%4\n\t.set reorder"
        : "=&f"(pResult[0]), "=&f"(pResult[1]), "=f"(pResult[2])
        : "f"(v0[0]), "f"(v0[1]), "f"(v0[2]), "f"(v1[0]), "f"(v1[1]), "f"(v1[2]));
}

#endif
