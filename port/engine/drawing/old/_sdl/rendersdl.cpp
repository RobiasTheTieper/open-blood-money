#include "engine/drawing/old/_sdl/rendersdl.h"
#include "openblood/frameclock.h"
#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/drawing/old/_sdl/viewportsdl.h"
#include "engine/debug/_sdl/debugstats.h"
#include "engine/debug/_sdl/debugui.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "engine/drawing/old/_sdl/zolddrawsdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/drawing/old/_sdl/meshsdl.h"
#include "engine/drawing/old/_sdl/litmeshsdl.h"
#include "engine/drawing/old/_sdl/postfiltersdl.h"
#include "engine/drawing/old/_sdl/pcmaterialsdl.h"
#include "engine/drawing/old/_sdl/enhancesdl.h"
#include "engine/drawing/old/_sdl/highlightsdl.h"
#include "engine/drawing/old/_sdl/shadowmapsdl.h"
#include "engine/drawing/old/_sdl/staticprojectionsdl.h"
#include "engine/system/_sdl/crashcontext.h"
#include "engine/system/_sdl/framepacingsdl.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/sysinterfacesdl.h"
#include "engine/system/sysinterface.h"
#include "engine/system/sysinput.h"
#include "engine/system/debugbreak.h"
#include <SDL3/SDL.h>
#include "engine/debug/_sdl/tracesdl.h"
#include "engine/mods/_sdl/modlua.h"

extern bool g_bInNukeAndRestart;

float g_CamPosOffsetY = 0.0f;
float g_CamSizeOffsetY = 0.0f;

static const float FADE_ALPHA_RANGE = 254.0f;
static const uint32 COLOR_MASK_RGB = 0x7;
static const float ASPECT_4_3 = 0.75f;

static SGpuSDL s_Gpu;
static SDrawListSDL s_DrawList;
static bool s_bGpuOpen;

bool PortHideCutsceneBars()
{
    return Settings().bHideCutsceneBars;
}

SDL_GPUDevice *RenderDeviceSDL()
{
    return s_bGpuOpen ? s_Gpu.pDevice : 0;
}

uint32 RenderGpuFrameSDL()
{
    return s_Gpu.lFrame;
}

uint32 RenderFrameRateSDL()
{
    return FrameRateSDL();
}

bool RenderSavePictureSDL(const char *pszPath)
{
    return s_bGpuOpen && GpuSavePicture(&s_Gpu, pszPath);
}

uint8 *RenderReadPictureSDL(uint32 *pWidth, uint32 *pHeight)
{
    return s_bGpuOpen ? GpuReadPicture(&s_Gpu, pWidth, pHeight) : 0;
}

bool RenderRequestWindowPictureSDL(const char *pszPath, uint32 *plDone)
{
    if (!s_bGpuOpen)
        return false;
    *plDone = GpuRequestWindowPicture(pszPath);
    return true;
}

uint32 RenderWindowPicturesDoneSDL()
{
    return GpuWindowPicturesDone();
}

void RenderShutdownSDL()
{
    if (!s_bGpuOpen)
        return;
    PcMaterialCacheClose();
    WorldSurfacesClear();
    TextureReleaseAll(s_Gpu.pDevice);
    MeshCacheClear(s_Gpu.pDevice);
    // The lit meshes' buffers belong to this device, which GpuClose destroys.
    // Left in the cache, the next session's first draw (CheckGeneration)
    // released them on its new device: after Quit to launcher and Play again
    // the game crashed in the Vulkan backend a few frames in, freeing memory
    // the old device had already freed.
    LitMeshCacheClear(s_Gpu.pDevice);
    PostFilterCustomShaderClose();
    EnhanceClose(s_Gpu.pDevice);
    ShadowMapClose(s_Gpu.pDevice);
    StaticProjectionClose(s_Gpu.pDevice);
    HighlightClose(s_Gpu.pDevice);
    DrawListClose(&s_DrawList);
    GpuClose(&s_Gpu);
    s_bGpuOpen = false;
}

static ZRenderSDL *RenderSDL()
{
    return static_cast<ZRenderSDL *>(g_pSysInterface->WindowFirst);
}

ZRenderSDL::ZRenderSDL()
    : ZRender(0, 0), m_Gpu(s_Gpu), m_DrawList(s_DrawList)
{
    g_fPortDrawDistanceScale = static_cast<float>(Settings().lDrawDistance);
    m_pLockDrawBaseMemory = 0;
    m_lNrFlipCallBacks = 0;
    m_bInScene = false;
    m_bGpu = false;
    m_lNextFrameTime = 0;
    m_pBackdrop = 0;
    m_fBackdropAspect = 1.0f;
    m_pRenderDraw = new ZOldDrawSDL;
}

ZRenderSDL::~ZRenderSDL()
{
    Close();
    FreeDrawBuffers();
    delete m_pRenderDraw;
    m_pRenderDraw = 0;
}

void ZRenderSDL::Init()
{
    if (s_bGpuOpen) {
        TextureReleaseAll(s_Gpu.pDevice);
        MeshCacheClear(s_Gpu.pDevice);
        DrawListReset(&s_DrawList);
    } else {
        s_bGpuOpen = GpuOpen(&s_Gpu) && DrawListOpen(&s_DrawList, &s_Gpu);
        // Once for a direct start; the launcher noted its device already.
        CrashContextNoteGpu(s_Gpu.pDevice);
    }
    m_bGpu = s_bGpuOpen;
    if (!m_bGpu) {
        // No device: with a display the player is told why and the game ends,
        // as there is nothing to show it on.
        if (!s_Gpu.pDevice && GpuReportUnavailable("SDL_CreateGPUDevice")) {
            SDL_Quit();
            exit(1);
        }
        SDL_Log("GPU unavailable, frames are not drawn");
    }
    g_pSysInterface->m_lResolution[0] = RENDER_WIDTH;
    g_pSysInterface->m_lResolution[1] = RENDER_HEIGHT;
    SetSize(RENDER_WIDTH, RENDER_HEIGHT);
    // The game's own widescreen flag widens the camera side planes by 16:9 over
    // 4:3 (ZCAMERA::SetCam6ClipPlanes) and picks the 16:9 letterbox borders;
    // PixelAspectXY keeps the 4:3 projection, so the picture only grows wider.
    SetWideScreen(GpuView().bWide);
    m_bInitialized = true;
    float fFontSize[2] = { 1.0f, 2.0f };
    SetFontSize(fFontSize);
}

bool ZRenderSDL::BeginScene()
{
    ZRender::BeginScene();
    if (m_bInScene)
        return false;
    BeginGameplayScene();
    m_bInScene = true;
    if (m_bGpu && GpuFollowWindow(&m_Gpu))
        SetWideScreen(GpuView().bWide);
    if (m_bGpu)
        DrawListReset(&m_DrawList);
    return true;
}

bool ZRenderSDL::EndScene()
{
    if (!m_bInScene)
        return false;
    m_bInScene = false;
    return true;
}

static void OverlayRect(SDrawListSDL *pList, float fLeft, float fTop, float fRight, float fBottom, uint32 lColor, uint32 lAlpha,
    SDL_GPUTexture *pTexture = 0, float fTextureAspect = 1.0f)
{
    SDrawUniformsSDL Vertex;
    DrawUniformsDefault(&Vertex);
    // Screen pixels; a full-screen fade covers the widescreen picture too.
    GpuScreenToClip(Vertex.ObjectToClip, 0.0f, 0.0f);
    GpuWidenScreenEdges(&fLeft, &fRight);
    SFragmentUniformsSDL Fragment;
    SDL_zero(Fragment);
    Fragment.Modulate[0] = pTexture ? 1.0f : 0.0f;
    uint32 lUniforms = DrawListAddUniforms(pList, &Vertex, &Fragment);
    SDrawStateSDL State;
    DrawStateOpaque(&State);
    State.lDepthTest = DRAW_DEPTH_ALWAYS;
    State.bDepthWrite = 0;
    State.lColorMask = COLOR_MASK_RGB;
    State.bBlend = lAlpha != 0;
    SDrawVertexSDL *pVertices = DrawListAddVertices(pList, &State, pTexture, pTexture ? DRAW_SAMPLER_LINEAR_CLAMP : DRAW_SAMPLER_POINT_CLAMP, lUniforms, 0, 6);
    if (!pVertices)
        return;
    // The texture fills the rectangle and loses what does not fit.
    const float fWide = GpuView().fDisplayAspect / fTextureAspect;
    const float fU = 0.5f * SDL_min(fWide, 1.0f);
    const float fV = 0.5f / SDL_max(fWide, 1.0f);
    const float Corners[6][2] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
    for (uint32 i = 0; i != 6; i++) {
        pVertices[i].Position[0] = Corners[i][0] < 0.0f ? fLeft : fRight;
        pVertices[i].Position[1] = Corners[i][1] < 0.0f ? fTop : fBottom;
        pVertices[i].Position[2] = 0.0f;
        pVertices[i].Position[3] = 1.0f;
        pVertices[i].UV[0] = 0.5f + fU * Corners[i][0];
        pVertices[i].UV[1] = 0.5f + fV * Corners[i][1];
        pVertices[i].Color[0] = static_cast<uint8>(lColor >> 16);
        pVertices[i].Color[1] = static_cast<uint8>(lColor >> 8);
        pVertices[i].Color[2] = static_cast<uint8>(lColor);
        pVertices[i].Color[3] = static_cast<uint8>(lAlpha);
    }
}

void ZRenderSDL::PresentOverlay(float fLeft, float fTop, float fRight, float fBottom, uint32 lColor, uint32 lAlpha)
{
    if (!m_bGpu)
        return;
    DrawListReset(&m_DrawList);
    DrawListKeepColor(&m_DrawList);
    OverlayRect(&m_DrawList, fLeft, fTop, fRight, fBottom, lColor, lAlpha);
    Present();
    DrawListReset(&m_DrawList);
}

void ZRenderSDL::SetBackdrop(SDL_GPUTexture *pTexture, float fAspect)
{
    if (m_pBackdrop)
        SDL_ReleaseGPUTexture(m_Gpu.pDevice, m_pBackdrop);
    m_pBackdrop = pTexture;
    m_fBackdropAspect = fAspect;
}

void ZRenderSDL::FadeScreen(float fTime, uint32 lColor)
{
    if (!m_bGpu)
        return;
    float fFramesPerSecond = g_pSysInterface->m_fFramesPerSecond;
    int32 lNrFrames = static_cast<int32>(fTime * fFramesPerSecond);
    uint64 lFrameNS = static_cast<uint64>(SDL_NS_PER_SECOND / fFramesPerSecond);
    uint64 lNext = SDL_GetTicksNS();
    float fWidth = static_cast<float>(GPU_TARGET_WIDTH);
    float fHeight = static_cast<float>(GPU_TARGET_HEIGHT);
    lColor &= 0xffffff;
    // The last picture lacks the mods' HUD: under a mission hold it would
    // show the scene the hold covers, so the fade starts at its end.
    if (ModRuntimeHoldCoversScreen())
        lNrFrames = 0;
    for (int32 lFrame = 0; lFrame < lNrFrames; lFrame++) {
        lNext += lFrameNS;
        uint64 lNow = SDL_GetTicksNS();
        if (lNow < lNext)
            SDL_DelayPrecise(lNext - lNow);
        float fPercent = static_cast<float>(lFrame) / static_cast<float>(lNrFrames + 1);
        fPercent = fPercent * fPercent;
        uint32 lPrc = static_cast<uint32>(fPercent * FADE_ALPHA_RANGE + 1.0f);
        PresentOverlay(0.0f, 0.0f, fWidth, fHeight, lColor, lPrc);
    }
    PresentOverlay(0.0f, 0.0f, fWidth, fHeight, lColor, 0);
}

void ZRenderSDL::WaitForNextFrame()
{
    if (DeterministicSDL())
        return;
    // With vertical sync at the refresh rate, the wait for a drawable paces
    // the frames to the refresh itself; a timer at the same rate as well
    // would drift against it.
    if (GpuSwapchainPaces(&m_Gpu, FrameRateSDL())) {
        m_FPS = FrameRateSDL();
        return;
    }
    uint64 lFrequency = SDL_GetPerformanceFrequency();
    uint64 lFrame = lFrequency / FrameRateSDL();
    uint64 lNow = SDL_GetPerformanceCounter();
    if (lNow < m_lNextFrameTime) {
        SDL_DelayPrecise((m_lNextFrameTime - lNow) * SDL_NS_PER_SECOND / lFrequency);
        lNow = SDL_GetPerformanceCounter();
    }
    if (m_lNextFrameTime + lFrame < lNow)
        m_lNextFrameTime = lNow;
    m_lNextFrameTime += lFrame;
    m_FPS = FrameRateSDL();
}

void ZRenderSDL::RenderScene()
{
    if (!m_bGpu)
        return;
    SDL_GPUCommandBuffer *pCommands = GpuBeginFrame(&m_Gpu);
    if (!pCommands)
        return;
    DrawListSubmit(&m_DrawList, pCommands);
    GpuSubmitScene(&m_Gpu);
}

void ZRenderSDL::Present()
{
    if (!m_bGpu)
        return;
    RenderScene();
    const SGpuPresentSDL present = GpuComposeFrame(&m_Gpu);
    GpuEndFrame(&m_Gpu, present);
}

static double RenderMilliseconds()
{
    static uint64 lFrequency = SDL_GetPerformanceFrequency();
    return static_cast<double>(SDL_GetPerformanceCounter()) * 1000.0 / static_cast<double>(lFrequency);
}

void ZRenderSDL::Flip()
{
    DebugStatsBeginGameFrame(m_DrawList.lNrCalls, m_DrawList.lNrVertices, m_DrawList.lNrIndices, m_DrawList.lNrUniforms,
        m_DrawList.lNrPasses, m_DrawList.bOverflow);
    double dStart = RenderMilliseconds();
    DebugUiBeginFrame();
    LauncherSettingsBeginFrame();
    DebugStatsAddOverlay(static_cast<float>(RenderMilliseconds() - dStart));
    // Waiting for a drawable after the timer can miss the slot and
    // cause a burst of catch-up frames. Let both waits share the budget.
    const uint64 lSceneStart = SDL_GetTicksNS();
    dStart = RenderMilliseconds();
    if (m_bGpu)
        RenderScene();
    const SGpuPresentSDL present = m_bGpu ? GpuComposeFrame(&m_Gpu) : SGpuPresentSDL{};
    const float fSceneMs = static_cast<float>(RenderMilliseconds() - dStart);
    const uint64 lSceneEnd = SDL_GetTicksNS();
    dStart = RenderMilliseconds();
    const uint64 lWaitStart = SDL_GetTicksNS();
    WaitForNextFrame();
    DebugStatsAddWait(static_cast<float>(RenderMilliseconds() - dStart));
    dStart = RenderMilliseconds();
    const uint64 lPresentStart = SDL_GetTicksNS();
    if (m_bGpu)
        GpuEndFrame(&m_Gpu, present);
    const uint64 lPresentEnd = SDL_GetTicksNS();
    const int32 lSlowPresentMs = TraceLevelSDL(TRACE_SLOW_PRESENT);
    if (lSlowPresentMs > 0 &&
        (lPresentEnd - lPresentStart) + (lSceneEnd - lSceneStart) >= static_cast<uint64>(lSlowPresentMs) * SDL_NS_PER_MS) {
        const double dTick = 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency());
        SDL_Log("slow render at frame %u: scene %.2f ms, present %.2f ms: upload %.2f (textures %u %.2f, meshes %u %.2f), passes %.2f, "
                "calls %.2f, finish %.2f, scene submit %.2f, acquire %.2f, submit %.2f",
            DebugStatsFrame(), static_cast<double>(lSceneEnd - lSceneStart) / SDL_NS_PER_MS,
            static_cast<double>(lPresentEnd - lPresentStart) / SDL_NS_PER_MS,
            static_cast<double>(g_DebugPresent.lUpload) * dTick, g_DebugPresent.lTextureUploads,
            static_cast<double>(g_DebugPresent.lTextureUpload) * dTick, g_DebugPresent.lMeshUploads,
            static_cast<double>(g_DebugPresent.lMeshUpload) * dTick, static_cast<double>(g_DebugPresent.lPassRuns) * dTick,
            static_cast<double>(g_DebugPresent.lCalls) * dTick, static_cast<double>(g_DebugPresent.lFinish) * dTick,
            static_cast<double>(g_DebugPresent.lSceneSubmit) * dTick, static_cast<double>(m_Gpu.lAcquireWaitNS) / SDL_NS_PER_MS, static_cast<double>(g_DebugPresent.lSubmit) * dTick);
    }
    DebugStatsAddRender(fSceneMs + static_cast<float>(RenderMilliseconds() - dStart));
    // The frame's own work: from the end of the last Present to this frame's
    // wait, less the wait for a drawable, plus this submission.
    static uint64 s_lLastPresentEnd;
    uint64 lWorkNS = 0;
    if (s_lLastPresentEnd && lWaitStart > s_lLastPresentEnd)
        lWorkNS = lWaitStart - s_lLastPresentEnd + (lPresentEnd - lPresentStart) - SDL_min(m_Gpu.lAcquireWaitNS, lWaitStart - s_lLastPresentEnd);
    s_lLastPresentEnd = lPresentEnd;
    if (m_bGpu)
        FramePacingFrame(m_Gpu.pWindow, FrameRateSDL(), lWorkNS);
    if (m_pRenderDraw)
        m_pRenderDraw->UpdateDynamic();
    if (SysInput::instance)
        SysInput::instance->Update();
    UpdateFlipCallBacks();
    DebugStatsEndFlip();
}

void ZRenderSDL::ToggleMode(int) {}

int32 GetRenderRightEdge()
{
    const SGpuViewSDL &view = GpuView();
    return static_cast<int32>(SDL_ceilf(view.fLeft + view.fWidth));
}

float ZRenderSDL::PixelAspectXY() const
{
    g_CamPosOffsetY = 0.0f;
    g_CamSizeOffsetY = 0.0f;
    // Always the 4:3 pixel shape: in widescreen the picture is drawn wider, not
    // squeezed, so the projection must not change with m_bWideScreen.
    float fAspect = static_cast<float>(GetSizeX()) / static_cast<float>(GetSizeY());
    return fAspect * ASPECT_4_3;
}

void ZRenderSDL::DrawMouse(int) {}

void ZRenderSDL::ProgressBar(float fPercent, uint32 dwColor1, uint32)
{
    if (!m_bInitialized)
        return;
    float fUsePercent = fPercent < 1.0f ? fPercent : 1.0f;
    if (m_pBackdrop) {
        // The game's thin dark bar would be lost on a picture.
        const float fLeft = GPU_TARGET_WIDTH * 0.125f, fWidth = GPU_TARGET_WIDTH * 0.75f;
        const float fTop = GPU_TARGET_HEIGHT * 0.93f, fHeight = 4.0f, fEdge = 2.0f;
        DrawListReset(&m_DrawList);
        // 0x80 is the texture's own brightness, as on the GS.
        OverlayRect(&m_DrawList, 0.0f, 0.0f, GPU_TARGET_WIDTH, GPU_TARGET_HEIGHT, 0x808080, 0, m_pBackdrop, m_fBackdropAspect);
        OverlayRect(&m_DrawList, fLeft - fEdge, fTop - fEdge, fLeft + fWidth + fEdge, fTop + fHeight + fEdge, 0, 0x58);
        OverlayRect(&m_DrawList, fLeft, fTop, fLeft + fWidth * fUsePercent, fTop + fHeight, 0xc01018, 0);
        Present();
        DrawListReset(&m_DrawList);
        return;
    }
    const float *pRect = g_pSysInterface->m_v4ProgressBarRect;
    int32 lSizeX = static_cast<int32>(pRect[2] * GetSizeX());
    int32 lSizeY = static_cast<int32>(pRect[3] * GetSizeY());
    int32 lStartX = static_cast<int32>(pRect[0] * GetSizeX());
    int32 lStartY = static_cast<int32>((1.0f - (pRect[1] + pRect[3])) * GetSizeY());
    int32 lBarEndX = static_cast<int32>(lStartX + lSizeX * fUsePercent);
    PresentOverlay(static_cast<float>(lStartX), static_cast<float>(lStartY), static_cast<float>(lBarEndX), static_cast<float>(lStartY + lSizeY),
        dwColor1 & 0xffffff, 0);
}

void ZRenderSDL::AddFlipCallBack(void (*pCallBack)(void *pData), void *pData)
{
    if (m_lNrFlipCallBacks == RENDER_MAX_FLIP_CALLBACKS)
        ZDebugBreak();
    m_FlipCallBacks[m_lNrFlipCallBacks].m_pCallBack = pCallBack;
    m_FlipCallBacks[m_lNrFlipCallBacks].m_pData = pData;
    m_lNrFlipCallBacks++;
}

void ZRenderSDL::UpdateFlipCallBacks()
{
    if (!g_bInNukeAndRestart) {
        for (uint32 i = 0; i != m_lNrFlipCallBacks; i++)
            m_FlipCallBacks[i].m_pCallBack(m_FlipCallBacks[i].m_pData);
    }
    m_lNrFlipCallBacks = 0;
}

void AddRenderFlipCallBack(void (*pCallBack)(void *pData), void *pData)
{
    RenderSDL()->AddFlipCallBack(pCallBack, pData);
}

void RenderUpdateFlipCallBacksSDL()
{
    ZRenderSDL *pRender = RenderSDL();
    if (pRender)
        pRender->UpdateFlipCallBacks();
}
