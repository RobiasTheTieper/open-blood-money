#pragma once

#include "openblood/engine_types.h"

struct lua_State;
struct SDL_GPUDevice;
struct SDrawListSDL;
struct SDrawStateSDL;
struct SDrawUniformsSDL;
struct SFragmentUniformsSDL;

// Prepared on the world reader thread. Once the launcher joins that
// thread, only the renderer touches these resources.
void WorldSurfacesRegister(lua_State *L);
void WorldSurfacesClear();
bool WorldSurfacesUpload(SDL_GPUDevice *device);
bool WorldSurfaceBound(uint32 tempHeader);
void DrawWorldSurface(SDrawListSDL *list, uint32 tempHeader, SDrawStateSDL &state,
    SDrawUniformsSDL &vertex, SFragmentUniformsSDL &fragment, const float *eye, uint32 fixAlpha);
