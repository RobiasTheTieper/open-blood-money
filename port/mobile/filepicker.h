#ifndef OPENBLOOD_PORT_MOBILE_FILEPICKER_H
#define OPENBLOOD_PORT_MOBILE_FILEPICKER_H

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif
void ShowIosGameFile(SDL_Window *pWindow, SDL_DialogFileCallback pCallback);
#ifdef __cplusplus
}
#endif

#endif
