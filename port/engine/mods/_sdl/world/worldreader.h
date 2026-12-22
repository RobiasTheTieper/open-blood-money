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
    // A PNG of the level's for one of the game's own screens, null for none.
    // Without this function the level does not use those screens.
    uint8 *(*picture)(const char *slot, size_t *size);
    // What the level says there.
    const char *(*text)(const char *key);
    // How wide a unit of the game's menus is on the screen for its height.
    double (*unit)();
};

// The scenes around a level, made of installed ones. Every picture that is of
// one of the game's missions is replaced or taken out.
bool BuildBriefing(const Host &host);
bool BuildDebriefing(const Host &host);
bool BuildNewspaper(const Host &host);

bool Build(const Host &host, const SModJson *document, const uint8 *binary, size_t size);
} // namespace World
