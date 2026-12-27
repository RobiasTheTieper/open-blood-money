#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_PRIMHANDLESDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_PRIMHANDLESDL_H

// The bounds-checked prim handle lookup the port's prim readers share
// (primdecodesdl.cpp, shadowdecodesdl.cpp).

#include "engine/drawing/zprimcontrolbase.h"
#include <SDL3/SDL_stdinc.h>

// The data a prim handle names, with bits 29 to 31 masked off (flags some
// records set on a handle), or 0 for handle 0 and handles past the table.
static inline const void *PrimHandleData(uint32 lHandle)
{
    const uint32 lIndex = lHandle & 0x1fffffff;
    if (!lIndex || lIndex >= SDL_arraysize(g_apPrimHandleToPointerTable))
        return 0;
    return g_apPrimHandleToPointerTable[lIndex];
}

#endif
