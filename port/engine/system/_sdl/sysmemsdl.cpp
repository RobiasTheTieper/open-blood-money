#include "engine/system/_ps2/sysmemps2.h"
#include "engine/system/normalallocator.h"
#include "engine/system/_sdl/systemallocatorsdl.h"
#include "engine/system/scratchpad.h"
#include "engine/system/_sdl/placementnewsdl.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>

char *g_pGlacierMem = 0;
uint32 g_lGlacierMemSize = 0;
static ZAllocatorNormal *s_pNormalAllocator;

// The loader's semaphores transfer exclusive ownership while a job runs.
// Keep diagnostics opt-in on release builds, with no locks on allocations.
static SDL_ThreadID s_HeapOwner;
static bool s_CheckHeap;

void GameHeapOwnerSDL(SDL_Thread *thread)
{
    if (s_CheckHeap)
        s_HeapOwner = thread ? SDL_GetThreadID(thread) : SDL_GetCurrentThreadID();
}

void ZSysMem::InitializeCriticalSection()
{
    s_CheckHeap = SDL_getenv("OPENBLOOD_CHECK_HEAP") != nullptr || SDL_ASSERT_LEVEL >= 2;
    GameHeapOwnerSDL(nullptr);
}

void ZSysMem::EnterCriticalSection()
{
    if (s_CheckHeap && s_HeapOwner != SDL_GetCurrentThreadID()) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "game heap accessed from a non-owner thread");
        SDL_TriggerBreakpoint();
    }
}

void ZSysMem::LeaveCriticalSection() {}

static ZAllocatorBase *DefaultAllocator()
{
    if (SDL_getenv("OPENBLOOD_SYSTEM_HEAP")) {
        static ZAllocatorSystem SystemAllocator;
        return &SystemAllocator;
    }
    alignas(ZAllocatorNormal) static unsigned char aStorage[sizeof(ZAllocatorNormal)];
    s_pNormalAllocator = new (aStorage) ZAllocatorNormal(g_pGlacierMem, g_lGlacierMemSize);
    return s_pNormalAllocator;
}

void ZSysMem::CreateAllocators()
{
    ZAllocatorBase *pDefault = DefaultAllocator();
    SetAllocator(DEFAULT_MEM, pDefault);
    SetAllocator(SLOW_MEM, pDefault);
    SetAllocator(FAST_MEM, pDefault);
    SetAllocator(STATIC_MEM, pDefault);
    SetAllocator(RENDERCPU_MEM, 0);
    SetAllocator(RENDERPRIMACCESS_MEM, 0);
}

void ZSysMem::DestroyAllocators()
{
    memset(m_pAllocatorList, 0, sizeof(m_pAllocatorList));
    if (s_pNormalAllocator) {
        s_pNormalAllocator->~ZAllocatorNormal();
        s_pNormalAllocator = 0;
    }
}
