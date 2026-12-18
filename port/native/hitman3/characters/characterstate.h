#pragma once

class ZHM3HmAs;
class ZLNKOBJ;

// Check the incoming outfit before detaching accessories or dropping a bundle.
ZLNKOBJ *OutfitGround(ZHM3HmAs *outfit);

// A bundle or old save can supply a count larger than the fixed outfit array.
template <typename T, unsigned N>
inline int OutfitAccessoryCount(const T (&)[N], int count)
{
    if (count < 0)
        return 0;
    return count > static_cast<int>(N) ? static_cast<int>(N) : count;
}

// -1 leaves the Controls preference alone. 0 disables auto-crouch and both
// Classic and Enhanced enable it for this use of the wire.
inline bool WireAutoCrouch(int mode, bool preference)
{
    return mode < 0 ? preference : mode != 0;
}

bool ReprisalWireAutoCrouch(bool preference);
