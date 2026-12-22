#pragma once
#include <stddef.h>
#include "openblood/engine_types.h"

struct SModJson;
namespace World {
// The host owns the source archives, cancellation flag and output buffers.
// Resource data returned by read is owned by the caller and freed with SDL_free.
struct Host {
    uint8 *(*read)(const char *name, const char *mission, size_t *size);
    uint8 *(*allocate)(const char *name, size_t size);
    bool (*zone)(const char *name, const double *bounds);
    bool (*progress)(int percent);
    // The colour of the background and haze, 0xrrggbb, and the texture of
    // everything that the level's lights do not reach.
    void (*sky)(uint32 horizon, uint32 unlit);
};

bool Build(const Host &host, const SModJson *document, const uint8 *binary, size_t size);
} // namespace World
