#ifndef OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_LAUNCHERARTSDL_H
#define OPENBLOOD_PORT_HITMAN3_HITMAN3__SDL_LAUNCHERARTSDL_H

#include "openblood/engine_types.h"
#include <SDL3/SDL.h>

enum {
    LAUNCHER_ART_MISSIONS = 16
};

struct SLauncherImage {
    SDL_GPUTexture *pTexture;
    uint32 lWidth;
    uint32 lHeight;
};

void LauncherArtInit(SDL_GPUDevice *pDevice);
void LauncherArtShutdown();
void LauncherArtEnsureLoaded(const char *pszGamePath, const char *const *apszFolders, int32 lCount, bool bSync);
bool LauncherArtMission(int32 lSlot, SLauncherImage *pImage);

struct SModLevelDef;
// The PNG that a custom level names, or false. The launcher keeps its copies
// until LauncherArtShutdown; the caller of LevelPictureLoad owns the texture.
bool LauncherArtLevel(const SModLevelDef &Level, SLauncherImage *pImage);
bool LevelPictureLoad(SDL_GPUDevice *pDevice, const SModLevelDef &Level, SLauncherImage *pImage);

#endif
