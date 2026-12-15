#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_PACKUNITCOLOR_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_PACKUNITCOLOR_H

#define ZPackUnitColorChannel(fVal, fScale, fZero, fBias, fOne) \
    static_cast<uint32>(static_cast<int32>((fBias) + ((fVal) < (fZero) ? (fZero) : (fVal) > (fOne) ? (fOne) \
                                                                                                   : (fVal)) \
            * (fScale)))
#define ZPackUnitColor(uRes, fX, fY, fZ, fScale, fZero, fBias, fOne) \
    do { \
        (uRes) = (ZPackUnitColorChannel(fZ, fScale, fZero, fBias, fOne) << 16) | (ZPackUnitColorChannel(fY, fScale, fZero, fBias, fOne) << 8) | ZPackUnitColorChannel(fX, fScale, fZero, fBias, fOne); \
    } while (0)

#endif
