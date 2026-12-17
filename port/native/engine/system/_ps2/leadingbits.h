#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_LEADINGBITS_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_LEADINGBITS_H

#include "openblood/engine_types.h"

inline int ZCountLeadingSignBits(int value)
{
    unsigned int bits = value < 0 ? ~value : value;
    return (bits ? __builtin_clz(bits) : 32) - 1;
}

inline uint32 HighestBit(int32 iValue)
{
    return 30 - ZCountLeadingSignBits(iValue);
}

#endif
