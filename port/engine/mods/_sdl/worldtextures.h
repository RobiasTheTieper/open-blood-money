#pragma once
#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/drawing/old/_sdl/texturesdl.h"

// The images of a world's high-detail surfaces, from PNG to what the GPU
// samples. Where it reads BC7 and BC5 they are compressed on every core the
// first time a level is loaded, and kept in the texture cache folder.
struct SWorldImage {
    // RGBA8 levels until WorldTexturesPrepare, then those in pixels.
    STextureImageSDL layout;
    uint8 *pixels;
    SDL_GPUTexture *texture;
    // The file, inside the level's GLB, until it has been read. An image
    // without one keeps the layout and pixels it has.
    const uint8 *png;
    size_t pngBytes;
    uint32 use;
};

// What the GPU reads, and the folder the compressed images are kept in ("" for
// none). It holds for every later world. Without it, images stay RGBA8.
void WorldTexturesSetup(bool bc7, bool bc5, const char *cacheFolder);
// Reads or makes every image's levels. progress gets percentages between from
// and to, on this thread, and stops the work by returning false. On failure
// SDL_GetError says why, and the images made so far keep their pixels.
bool WorldTexturesPrepare(SWorldImage *images, uint32 count, bool (*progress)(int), int from, int to);
