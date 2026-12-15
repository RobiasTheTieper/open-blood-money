#ifndef OPENBLOOD_INCLUDE_ENGINE_ZSTDLIB__PS2_PS2_OPTIMIZE_H
#define OPENBLOOD_INCLUDE_ENGINE_ZSTDLIB__PS2_PS2_OPTIMIZE_H

inline void ZCopyQuadWords(void *pDest, const void *pSrc, int iByteSize) {
    void *pQuad;
    const void *piEnd = static_cast<const char *>(pSrc) + iByteSize;
    void *pTo = pDest;
    const void *pFrom = pSrc;
    __asm__ __volatile__(".set noreorder\n"
                         "1:\n\t"
                         "lq %2,0(%1)\n\t"
                         "nop\n\t"
                         "nop\n\t"
                         "nop\n\t"
                         "addiu %1,%1,16\n\t"
                         "addiu %0,%0,16\n\t"
                         "bne %1,%3,1b\n\t"
                         "sq %2,-16(%0)\n\t"
                         ".set reorder"
        : "+r"(pTo), "+r"(pFrom), "=&r"(pQuad)
        : "r"(piEnd)
        : "memory");
}

#endif
