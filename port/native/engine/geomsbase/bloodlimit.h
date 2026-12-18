#pragma once

#include "openblood/engine_types.h"

namespace BloodLimit {

// The original level file and save have fixed arrays. Extra marks are runtime
// objects. A splatter crossing a seam can draw on more than one surface.
static const uint32 SaveSlots = 16;
static const uint32 MaxSplats = 128;
static const uint32 MaxPrims = 2 * MaxSplats;
static const uint32 BytesPerPrim = 2048;

inline uint32 FromChoice(int32 choice)
{
    return choice >= 1 && choice <= 3 ? 32u << (choice - 1) : 0;
}

uint32 ExtraPrimBytes();

inline bool EvictOldest(uint32 activeCount, uint32 limit, uint32 capacity)
{
    return activeCount >= (limit ? limit : capacity - 1);
}

// The active queue wraps independently of the mark slots it names. Old slots
// can be reused in any order after fading. A negative index writes an empty slot.
inline int SaveIndex(uint32 slot, uint32 read, uint32 write, uint32 capacity, const uint8 *active)
{
    const uint32 mask = capacity - 1;
    const uint32 count = (write - read) & mask;
    const uint32 keep = count < SaveSlots ? count : SaveSlots;
    return slot < keep ? active[(write - keep + slot) & mask] : -1;
}

} // namespace BloodLimit
