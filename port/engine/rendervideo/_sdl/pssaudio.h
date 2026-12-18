#pragma once

#include "engine/system/_sdl/portbytes.h"

// SShd describes this packet. SSbd instead declares the whole sample stream.
// Return the bytes to skip, zero for PCM, or -1 for a truncated header.
inline int PssAudioHeaderSize(const uint8_t *bytes, int available)
{
    if (available < 4)
        return 0;
    const bool header = !memcmp(bytes, "SShd", 4);
    if (!header && memcmp(bytes, "SSbd", 4))
        return 0;
    if (available < 8)
        return -1;
    if (!header)
        return 8;
    const uint32_t size = PortReadU32LE(bytes + 4);
    return size >= 16 && size <= static_cast<uint32_t>(available - 8) ? 8 + static_cast<int>(size) : -1;
}
