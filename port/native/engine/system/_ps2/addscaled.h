#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_ADDSCALED_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_ADDSCALED_H

#define ZAddScaled(pDest, pBase, pDirection, fScale) \
    do { \
        float vResult[3]; \
        vResult[0] = (pBase)[0] + (fScale) * (pDirection)[0]; \
        vResult[1] = (pBase)[1] + (fScale) * (pDirection)[1]; \
        vResult[2] = (pBase)[2] + (fScale) * (pDirection)[2]; \
        (pDest)[0] = vResult[0]; \
        (pDest)[1] = vResult[1]; \
        (pDest)[2] = vResult[2]; \
    } while (0)

#endif
