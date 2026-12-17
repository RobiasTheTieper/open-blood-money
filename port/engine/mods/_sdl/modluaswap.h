#pragma once
#include <SDL3/SDL.h>

// Only one package is replaced at a time. Park its live bindings while
// entry and init run. Neither tasks nor the renderer tick during the swap.
inline void SwapLuaOwner(char *field, size_t capacity, const char *id)
{
    if (!SDL_strcmp(field, id))
        SDL_strlcpy(field, "@parked", capacity);
    else if (!SDL_strcmp(field, "@parked"))
        SDL_strlcpy(field, id, capacity);
}
