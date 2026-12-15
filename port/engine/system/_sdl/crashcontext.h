#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_CRASHCONTEXT_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_CRASHCONTEXT_H

#include "openblood/engine_types.h"

// A small ring of preformatted lines describing what the port was doing, so the
// crash handler can write it out without formatting anything in a signal
// handler. Port code adds a line for each user-visible action (scene load,
// state save/load, item give) and the main loop keeps the scene, frame and game
// time current.
enum {
    CRASH_CONTEXT_LINES = 64,
    CRASH_CONTEXT_LINE_SIZE = 192
};

void CrashContextSetScene(const char *pszScene);
void CrashContextSetFrame(uint32 lFrame, float fTime);
void CrashContextAdd(const char *pszFormat, ...);

// What a report about someone else's machine needs first: the build, the
// system and the GPU, each logged once and kept for the top of the report.
// CrashContextNoteSystem is called at startup; CrashContextNoteGpu with each
// device made (a device with the same name and driver is noted once).
struct SDL_GPUDevice;
void CrashContextNoteSystem();
void CrashContextNoteGpu(SDL_GPUDevice *pDevice);

// Async-signal-safe: writes the build and system lines, the header and every
// stored line with write(2).
void CrashContextWrite(int iFileDescriptor);

#endif
