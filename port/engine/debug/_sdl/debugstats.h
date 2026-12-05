#ifndef OPENBLOOD_PORT_ENGINE_DEBUG__SDL_DEBUGSTATS_H
#define OPENBLOOD_PORT_ENGINE_DEBUG__SDL_DEBUGSTATS_H

#include "openblood/engine_types.h"

// One sample per rendered frame, kept for the performance panel's graphs. The
// collector is independent of Dear ImGui so the renderer and the main loop can
// record timings even when the overlay is closed.
enum {
    DEBUG_STATS_SAMPLES = 240
};

struct SDebugFrameStats {
    float fFrameMs;      // wall time between the previous Flip and this one
    float fMainLoopMs;   // ZEngineDataBase::MainLoop
    float fRenderMs;     // ZRenderSDL::Present, the draw list submission
    float fWaitMs;       // ZRenderSDL::WaitForNextFrame
    float fSwapchainMs;  // part of fRenderMs waiting for a drawable (display refresh or GPU)
    float fBetweenMs;    // the end of the previous Flip to the start of this one: the frame's update
    float fOverlayMs;    // DebugUiBeginFrame in Flip: the debug overlay and the mods' HUD drawing
    uint32 lDrawCalls;
    uint32 lVertices;
    uint32 lIndices;
    uint32 lUniforms;
    uint32 lPasses;
    bool bOverflow;
    uint32 lTextures;
    uint32 lMeshes;
    uint32 lHeapFree;
    uint32 lHeapTotal;
    uint32 lScriptCalls;  // engine interfaces the scripts called this frame
};

void DebugStatsBeginGameFrame(uint32 lDrawCalls, uint32 lVertices, uint32 lIndices, uint32 lUniforms, uint32 lPasses, bool bOverflow);
void DebugStatsAddMainLoop(float fMs);
void DebugStatsAddRender(float fMs);
void DebugStatsAddWait(float fMs);
void DebugStatsAddSwapchainWait(float fMs);
void DebugStatsEndFlip();
void DebugStatsAddOverlay(float fMs);

const SDebugFrameStats &DebugStatsAt(uint32 lAge);
uint32 DebugStatsCount();
float DebugStatsAverageFrameMs(uint32 lSamples);
float DebugStatsSlowestFrameMs(uint32 lSamples);
// The flips so far, the frame number the perf log's hitches give. The
// profiler's sampling thread tags each sample with it.
uint32 DebugStatsFrame();

#endif
