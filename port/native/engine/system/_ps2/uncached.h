#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM__PS2_UNCACHED_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM__PS2_UNCACHED_H

#include "openblood/engine_types.h"

// Requests handed to the DMA controller must be written through the EE
// uncached window: the low 256 MB physical address ORed with 0x20000000.
enum {
    Z_EE_PHYSICAL_MASK = 0x0fffffff,
    Z_EE_UNCACHED_BASE = 0x20000000
};

inline uintptr ZUncachedAddress(uintptr address)
{
    return address;
}

#endif
