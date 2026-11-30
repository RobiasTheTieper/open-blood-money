#ifndef OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_LAUNCHERMODELSDL_H
#define OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_LAUNCHERMODELSDL_H

#include "openblood/engine_types.h"
#include <SDL3/SDL.h>

// Renders a 3D rotating model of the Dual Silverballers loaded from the active
// game installation (PC install or PS2 ISO) on the right side of the launcher
// main screen, behind the UI.

void LauncherModelInit(SDL_GPUDevice *pDevice, SDL_GPUTextureFormat SwapchainFormat);
void LauncherModelShutdown();
// Ensures the model for pszGamePath (PC install folder or PS2 ISO path) is
// loaded or loading. Pass bSync = true for headless captures.
void LauncherModelEnsureLoaded(const char *pszGamePath, bool bSync);
// True once the GPU meshes and textures are ready to draw.
bool LauncherModelReady();
// Clears pColorTarget to the White Room alabaster background and draws the
// rotating Dual Silverballers with a depth buffer. Call before rendering ImGui
// with SDL_GPU_LOADOP_LOAD.
void LauncherModelDraw(SDL_GPUCommandBuffer *pCommands, SDL_GPUTexture *pColorTarget,
    uint32 lWidth, uint32 lHeight, float fDeltaSeconds, bool bIcon = false);

#endif
