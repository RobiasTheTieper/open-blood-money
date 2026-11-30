#include "engine/debug/_sdl/debugstats.h"
#include "engine/drawing/old/_sdl/meshsdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/system/sysmem.h"
#include "engine/system/mallocallocator.h"
#include "engine/system/_ps2/sysmemps2.h"
#include "openblood/scriptlevel.h"
#include "engine/drawing/renderbase.h"
#include "engine/enginedata/enginedatabase.h"

extern ZEngineDataBase *g_pEngineData;
extern ZSysInterface *g_pSysInterface;
#include "openblood/crt.h"
#include <SDL3/SDL.h>

struct SDebugStatBuffer {
    SDebugFrameStats Samples[DEBUG_STATS_SAMPLES];
    uint32 lWrite;
    uint32 lCount;
    uint64 lLastFlip;
    uint64 lLastScriptCalls;
    uint64 lFrequency;
    uint32 lFrames;
};

extern uint64 g_ScriptCallCount;
#if !defined(OPENBLOOD_TARGET_PS2)
extern int g_DebugLiveItems;
extern int g_DebugLiveFreeStacks;
extern int g_DebugItemStateRefs;
extern uint32 g_lLastScriptMessage;
extern uint32 g_ScriptMessageCounts[0x10000];
#endif

static SDebugStatBuffer s_Stats;

static double StatsSeconds(uint64 lTicks)
{
    if (!s_Stats.lFrequency)
        s_Stats.lFrequency = SDL_GetPerformanceFrequency();
    return static_cast<double>(lTicks) / static_cast<double>(s_Stats.lFrequency);
}

static SDebugFrameStats &CurrentSample()
{
    return s_Stats.Samples[s_Stats.lWrite];
}

static void ReadHeap(SDebugFrameStats &Sample)
{
    Sample.lHeapFree = 0;
    Sample.lHeapTotal = g_lGlacierMemSize;
    if (!ISysMem::Exists())
        return;
    ZAllocatorBase *pAllocator = ISysMem::Instance().GetAllocator(DEFAULT_MEM);
    if (!pAllocator)
        return;
    Sample.lHeapFree = pAllocator->GetFreeTotal();
}

void DebugStatsBeginGameFrame(uint32 lDrawCalls, uint32 lVertices, uint32 lIndices, uint32 lUniforms, uint32 lPasses, bool bOverflow)
{
    if (!s_Stats.lFrequency)
        s_Stats.lFrequency = SDL_GetPerformanceFrequency();
    uint64 lNow = SDL_GetPerformanceCounter();
    SDebugFrameStats &Sample = CurrentSample();
    if (s_Stats.lCount == 0)
        Sample.fFrameMs = 0.0f;
    else
        Sample.fFrameMs = static_cast<float>((StatsSeconds(lNow) - StatsSeconds(s_Stats.lLastFlip)) * 1000.0);
    Sample.lDrawCalls = lDrawCalls;
    Sample.lVertices = lVertices;
    Sample.lIndices = lIndices;
    Sample.lUniforms = lUniforms;
    Sample.lPasses = lPasses;
    Sample.bOverflow = bOverflow;
    Sample.lTextures = TextureLiveCount();
    Sample.lMeshes = MeshCacheCount();
    Sample.lScriptCalls = static_cast<uint32>(g_ScriptCallCount - s_Stats.lLastScriptCalls);
    s_Stats.lLastScriptCalls = g_ScriptCallCount;
    ReadHeap(Sample);
    s_Stats.lLastFlip = lNow;
    if (s_Stats.lCount < DEBUG_STATS_SAMPLES)
        s_Stats.lCount++;
    s_Stats.lWrite = (s_Stats.lWrite + 1) % DEBUG_STATS_SAMPLES;
    memset(&CurrentSample(), 0, sizeof(SDebugFrameStats));
    if (SDL_getenv("OPENBLOOD_DEBUG_UI_TRACE") && Sample.lDrawCalls && s_Stats.lFrames % 50 == 0)
        SDL_Log("debug stats: %.2f ms, engine update %.2f ms, %u draw calls, %u script calls, heap %.1f of %.1f MB, "
                "%d items, %d free stacks, %d state refs, frame time %.3f",
            Sample.fFrameMs, Sample.fMainLoopMs - Sample.fRenderMs - Sample.fWaitMs, Sample.lDrawCalls, Sample.lScriptCalls,
            static_cast<double>(Sample.lHeapTotal - Sample.lHeapFree) / (1024.0 * 1024.0),
            static_cast<double>(Sample.lHeapTotal) / (1024.0 * 1024.0), g_DebugLiveItems, g_DebugLiveFreeStacks,
            g_DebugItemStateRefs, g_pSysInterface ? static_cast<double>(g_pSysInterface->FrameTime.secs) / 1024.0 : 0.0);
    // A script that spins (a cutscene waiting for an event that never comes)
    // shows up as an enormous script call count per frame. Report which script
    // it is once, with the messages it is hammering.
    static bool s_bScriptRunawayReported = false;
    if (Sample.lScriptCalls > 100000 && !s_bScriptRunawayReported) {
        s_bScriptRunawayReported = true;
        uint32 aUsed[5];
        char szTop[160];
        int lOffset = 0;
        for (int rank = 0; rank < 5; rank++) {
            uint32 lBest = 0;
            uint32 lBestCount = 0;
            for (uint32 i = 0; i < 0x10000; i++) {
                bool bUsed = false;
                for (int j = 0; j < rank; j++)
                    bUsed = bUsed || aUsed[j] == i;
                if (!bUsed && g_ScriptMessageCounts[i] > lBestCount) {
                    lBest = i;
                    lBestCount = g_ScriptMessageCounts[i];
                }
            }
            if (!lBestCount)
                break;
            aUsed[rank] = lBest;
            lOffset += SDL_snprintf(szTop + lOffset, sizeof(szTop) - lOffset, " %04x x%u", lBest, lBestCount);
        }
        SDL_Log("script runaway: %u calls this frame, script %s on %x, last message %04x, top:%s, pause %d",
            Sample.lScriptCalls, ScriptRunningName(), ScriptRunningObject(), static_cast<unsigned>(g_lLastScriptMessage),
            szTop, g_pEngineData ? static_cast<int>(g_pEngineData->m_bPause) : -1);
    } else if (Sample.lScriptCalls < 20000 && s_bScriptRunawayReported) {
        s_bScriptRunawayReported = false;
    }
    s_Stats.lFrames++;
}

void DebugStatsAddMainLoop(float fMs)
{
    CurrentSample().fMainLoopMs += fMs;
}

void DebugStatsAddRender(float fMs)
{
    CurrentSample().fRenderMs += fMs;
}

void DebugStatsAddWait(float fMs)
{
    CurrentSample().fWaitMs += fMs;
}

const SDebugFrameStats &DebugStatsAt(uint32 lAge)
{
    if (lAge >= s_Stats.lCount)
        lAge = s_Stats.lCount ? s_Stats.lCount - 1 : 0;
    uint32 lIndex = (s_Stats.lWrite + DEBUG_STATS_SAMPLES - 1 - lAge) % DEBUG_STATS_SAMPLES;
    return s_Stats.Samples[lIndex];
}

uint32 DebugStatsCount()
{
    return s_Stats.lCount;
}

float DebugStatsAverageFrameMs(uint32 lSamples)
{
    if (!s_Stats.lCount)
        return 0.0f;
    if (lSamples > s_Stats.lCount)
        lSamples = s_Stats.lCount;
    float fTotal = 0.0f;
    for (uint32 i = 0; i != lSamples; i++)
        fTotal += DebugStatsAt(i).fFrameMs;
    return lSamples ? fTotal / static_cast<float>(lSamples) : 0.0f;
}

float DebugStatsSlowestFrameMs(uint32 lSamples)
{
    if (!s_Stats.lCount)
        return 0.0f;
    if (lSamples > s_Stats.lCount)
        lSamples = s_Stats.lCount;
    float fSlowest = 0.0f;
    for (uint32 i = 0; i != lSamples; i++) {
        float fSample = DebugStatsAt(i).fFrameMs;
        if (fSample > fSlowest)
            fSlowest = fSample;
    }
    return fSlowest;
}
