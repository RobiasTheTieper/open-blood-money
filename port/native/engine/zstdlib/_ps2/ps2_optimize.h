#ifndef OPENBLOOD_INCLUDE_ENGINE_ZSTDLIB__PS2_PS2_OPTIMIZE_H
#define OPENBLOOD_INCLUDE_ENGINE_ZSTDLIB__PS2_PS2_OPTIMIZE_H

inline void ZCopyQuadWords(void *pDest, const void *pSrc, int iByteSize)
{
    const unsigned char *pFrom = static_cast<const unsigned char *>(pSrc);
    unsigned char *pTo = static_cast<unsigned char *>(pDest);
    for (int i = 0; i < iByteSize; i += 16) {
        __builtin_memcpy(pTo + i, pFrom + i, 16);
    }
}

#endif
