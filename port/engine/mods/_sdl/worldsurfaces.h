#pragma once
#include <stddef.h>

#include "openblood/engine_types.h"

struct SDL_GPUDevice;
struct SDrawListSDL;
struct SDrawStateSDL;
struct SDrawUniformsSDL;
struct SFragmentUniformsSDL;

// Prepared on the world reader thread. Once the launcher joins that
// thread, only the renderer touches these resources.
struct WorldStream {
    const uint8 *data = nullptr;
    uint32 stride = 0, component = 0;

    float get(uint32 i, uint32 k) const;
    uint32 index(uint32 i) const;
};

struct WorldPrimitive {
    uint32 nv, ni;
    uint32 used; // how many vertices the index names, or 0 for all of them
    WorldStream pos, normal, uv, color, index, lightUV;
    double transform[12];
};

// What an image holds decides how it is compressed (worldtextures.h).
enum {
    WORLD_IMAGE_COLOR,
    WORLD_IMAGE_NORMAL,
    WORLD_IMAGE_LIGHT
};

// data stays in place until WorldSurfaceImagesPrepare has read every image.
uint32 WorldSurfaceImage(const uint8 *data, size_t bytes, uint32 use);
// What a room looks like from its centre. Without a box it is far away.
uint32 WorldSurfaceProbe(const uint8 *data, size_t bytes, const double *centre, const double *box);
uint32 WorldSurfaceBegin(uint32 nv, uint32 ni, const uint32 *maps, uint32 probe, const double *properties);
bool WorldSurfaceAppend(const WorldPrimitive &primitive, const double *plane);
bool WorldSurfaceFinish(float *bounds);
bool WorldSurfaceBind(uint32 handle, uint32 id);
void WorldSurfacesClear();
bool WorldSurfaceImagesPrepare(bool (*progress)(int), int from, int to);
bool WorldSurfacesUpload(SDL_GPUDevice *device);
bool WorldSurfaceBound(uint32 tempHeader);
void DrawWorldSurface(SDrawListSDL *list, uint32 tempHeader, SDrawStateSDL &state,
    SDrawUniformsSDL &vertex, SFragmentUniformsSDL &fragment, const float *eye, uint32 fixAlpha);
