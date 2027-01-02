#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/drawing/old/_sdl/movieframing.h"
#include "hitman3/gui/_sdl/hudanchorsdl.h"
#include "engine/drawing/old/_sdl/enhancesdl.h"
#include "engine/debug/_sdl/debugui.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "engine/debug/_sdl/debugstats.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/safeareasdl.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/sysinterfacesdl.h"
#include <zlib.h>
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
#include "app_icon.h"
#endif

static const uint32 CAPTURE_EVERY_DEFAULT = 30;
static const uint32 CAPTURE_LIMIT_DEFAULT = 20;
static const uint32 BYTES_PER_PIXEL = 4;

static uint32 EnvironmentNumber(const char *pszName, uint32 lDefault)
{
    const char *pszValue = SDL_getenv(pszName);
    if (!pszValue || !*pszValue)
        return lDefault;
    return static_cast<uint32>(SDL_strtoul(pszValue, 0, 10));
}

static SDL_GPUTextureFormat ChooseDepthFormat(SDL_GPUDevice *pDevice, SDL_GPUTextureUsageFlags Usage)
{
    const SDL_GPUTextureFormat Formats[] = {
        SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT,
        SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT,
        SDL_GPU_TEXTUREFORMAT_D32_FLOAT
    };
    for (uint32 i = 0; i != SDL_arraysize(Formats); i++) {
        if (SDL_GPUTextureSupportsFormat(pDevice, Formats[i], SDL_GPU_TEXTURETYPE_2D, Usage))
            return Formats[i];
    }
    return SDL_GPU_TEXTUREFORMAT_INVALID;
}

static const float ASPECT_4_3 = 4.0f / 3.0f;
static const float ASPECT_16_9 = 16.0f / 9.0f;

static SGpuViewSDL s_View = { 0.0f, static_cast<float>(GPU_TARGET_WIDTH), 1.0f, 1.0f, GPU_TARGET_WIDTH, GPU_TARGET_HEIGHT, ASPECT_4_3, false };

const SGpuViewSDL &GpuView()
{
    return s_View;
}

// Widescreen is 16:9. The game's own widescreen culling (ZCAMERA::
// SetCam6ClipPlanes with ZRender::m_bWideScreen) widens the side planes by
// exactly 16:9 over 4:3, which is what lets the extra width show geometry.
//
// The picture is drawn at the size it takes in the window (its height there,
// in pixels, never below the PS2's 448), times the render resolution setting:
// 50% to 400%, below 100% to draw fewer pixels on a slow graphics card and
// scale them up, above it to draw more and scale down for smoother edges. A
// reduced picture keeps at least the PS2's 448 lines (or the window's, if
// fewer). It follows the window: a resized window gets a picture of its own
// size and shape from the next frame.
static const uint32 TARGET_HEIGHT_MAX = 8192;
static const uint32 TARGET_WIDTH_MAX = DISPLAY_FILLS_PAGE ? 8192 : 16384;

// The window the picture is shown in, for the PC version's HUD size.
static SDL_Window *s_pViewWindow;
static SDL_FPoint s_SafeUiScale = { 1.0f, 1.0f };

SDL_FPoint GpuSafeUiScale()
{
    return s_SafeUiScale;
}

static SDL_FPoint SafeUiScale(SDL_Window *window, int width, int height)
{
    int w, h;
    if (!window || width <= 0 || height <= 0 || !SDL_GetWindowSize(window, &w, &h) || w <= 0 || h <= 0)
        return { 1.0f, 1.0f };
    const SDL_FRect area = WindowSafeArea(window);
    if (area.x == 0 && area.y == 0 && area.w == w && area.h == h)
        return { 1.0f, 1.0f };
    float rect[4];
    GpuPictureRect(static_cast<float>(width), static_cast<float>(height), rect);
    const float x = static_cast<float>(w) / width;
    const float y = static_cast<float>(h) / height;
    const SDL_FRect picture = { rect[0] * x, rect[1] * y, rect[2] * x, rect[3] * y };
    if (picture.w <= 0 || picture.h <= 0)
        return { 1.0f, 1.0f };
    const SDL_FRect safe = SafeContentRect(picture, area, true);
    return { safe.w / picture.w, safe.h / picture.h };
}

SDL_Window *GpuWindow()
{
    return s_pViewWindow;
}

// The narrowest picture shape the window gets; a narrower window letterboxes
// it (GpuSetMinimumAspect).
static float s_fMinimumAspect;

void GpuSetMinimumAspect(float fAspect)
{
    s_fMinimumAspect = fAspect;
}

static void ComputeView(SDL_Window *pWindow)
{
    s_pViewWindow = pWindow;
    const SSettingsSDL &Display = Settings();
    const uint32 lRequested =
        static_cast<uint32>(SDL_clamp(Display.lRenderScale, static_cast<int32>(RENDER_SCALE_MIN), static_cast<int32>(RENDER_SCALE_MAX)));
    // A linear 2:1 resolve averages each 2x2 block of samples.
    const uint32 lPercent = Display.lAntiAliasing == ANTI_ALIASING_SSAA ? 2u * RENDER_SCALE_NATIVE : lRequested;
    int iWindowWidth = 0;
    int iWindowHeight = 0;
    if (pWindow)
        SDL_GetWindowSizeInPixels(pWindow, &iWindowWidth, &iWindowHeight);
    const int iRefWidth = iWindowWidth > 0 ? iWindowWidth : Display.lWindowWidth;
    const int iRefHeight = iWindowHeight > 0 ? iWindowHeight : Display.lWindowHeight;
    float fAspect = ASPECT_16_9;
    if (iRefWidth > 0 && iRefHeight > 0)
        fAspect = SDL_clamp(static_cast<float>(iRefWidth) / static_cast<float>(iRefHeight), 0.5f, 4.0f);
    if (fAspect < s_fMinimumAspect)
        fAspect = s_fMinimumAspect;
    s_View.fDisplayAspect = fAspect;
    // Insets can change without a resize (e.g. transient Android system bars).
    s_SafeUiScale = SafeUiScale(pWindow, iWindowWidth, iWindowHeight);
    s_View.bWide = fAspect > 1.45f;
    s_View.fWidth = GPU_TARGET_WIDTH * s_View.fDisplayAspect / ASPECT_4_3;
    s_View.fLeft = (GPU_TARGET_WIDTH - s_View.fWidth) * 0.5f;
    // The picture's shape matches the window's resolution with square pixels
    // (the PS2's 512 x 448 is not square).
    float fFitHeight = static_cast<float>(GPU_TARGET_HEIGHT);
    const float fShape = s_View.fDisplayAspect;
    if (iWindowWidth > 0 && iWindowHeight > 0) {
        fFitHeight = static_cast<float>(iWindowHeight);
        fFitHeight = SDL_min(fFitHeight, static_cast<float>(iWindowWidth) / s_View.fDisplayAspect);
    }
    const float fMinHeight = DISPLAY_FULLSCREEN_ONLY && iWindowHeight > 0 ? 1.0f : static_cast<float>(GPU_TARGET_HEIGHT);
    const uint32 lBase = static_cast<uint32>(SDL_max(fFitHeight, fMinHeight) + 0.5f);
    const uint32 lScaled = (lBase * lPercent + RENDER_SCALE_NATIVE / 2) / RENDER_SCALE_NATIVE;
    const uint32 lFloor = SDL_min(lBase, static_cast<uint32>(GPU_TARGET_HEIGHT));
    const uint32 lMaxHeight = SDL_min(TARGET_HEIGHT_MAX, static_cast<uint32>(static_cast<float>(TARGET_WIDTH_MAX) / fShape));
    s_View.lHeight = SDL_min(SDL_max(lScaled, lFloor), lMaxHeight);
    s_View.lWidth = static_cast<uint32>(static_cast<float>(s_View.lHeight) * fShape + 0.5f);
    s_View.fScaleY = static_cast<float>(s_View.lHeight) / static_cast<float>(GPU_TARGET_HEIGHT);
    s_View.fScaleX = static_cast<float>(s_View.lWidth) / s_View.fWidth;
}

// ZOSD's widescreen HUD anchoring (zdrawbuffer.h): the picture's extra width on
// each side, in logical pixels.
float PortHudEdgeShift()
{
    return Settings().bHudToEdges && s_View.bWide ? -s_View.fLeft : 0.0f;
}

// Desktop uses a logical canvas that follows the picture, including on
// high-DPI displays. Phones and tablets follow the display density.
float GpuDesktopUiScale()
{
    const int32 percent = Settings().lUiScale;
    return percent <= UI_SCALE_AUTO ? 1.0f : static_cast<float>(SDL_min(percent, static_cast<int32>(UI_SCALE_MAX))) / 100.0f;
}

bool GpuOriginalUiScale()
{
    if (DISPLAY_FULLSCREEN_ONLY)
        return false;
    const int32 lUiScale = Settings().lUiScale;
    // A browser on a phone keeps the larger menus to tap on.
    return lUiScale == UI_SCALE_ORIGINAL ||
        (lUiScale == UI_SCALE_AUTO && PcDataActive() && !DiscIsXbox360() && !TouchControlsActive());
}

// Window pixels to a pixel of the PC version, which draws one to one. A picture
// taller than 1080 lines shows its interface as large as at 1080, as the PC
// version run at 1080p and scaled up by the display does, and a Retina display
// counts its points. At least the PC's lowest resolution, 640 x 480, is kept.
static float PcPixelScale(SDL_Window *pWindow, float fPictureHeight)
{
    const float fDensity = pWindow ? SDL_GetWindowPixelDensity(pWindow) : 1.0f;
    return SDL_min(SDL_max(SDL_max(fDensity, 1.0f), fPictureHeight / 1080.0f), fPictureHeight / HUD_MIN_SCALED_HEIGHT);
}

void GpuUpdateUiScale()
{
    SSettingsSDL &S = Settings();
    int iWidth = 0;
    int iHeight = 0;
    if (DISPLAY_FULLSCREEN_ONLY || S.lUiScale <= UI_SCALE_MAX || !s_pViewWindow || !SDL_GetWindowSizeInPixels(s_pViewWindow, &iWidth, &iHeight))
        return;
    float Rect[4];
    GpuPictureRect(static_cast<float>(iWidth), static_cast<float>(iHeight), Rect);
    if (Rect[3] < static_cast<float>(GPU_TARGET_HEIGHT))
        return;
    const int32 lWas = S.lUiScale;
    S.lUiScale = UiScaleFromPixels(lWas, Rect[3]);
    SDL_Log("settings: the UI scale of %d%% saved by an older version is %d%% of the picture now", lWas, S.lUiScale);
}

static float HudPixelScale(SDL_Window *pWindow, float fPictureHeight)
{
    if (!DISPLAY_FULLSCREEN_ONLY)
        return GpuOriginalUiScale() ? PcPixelScale(pWindow, fPictureHeight) : fPictureHeight / 720.0f * GpuDesktopUiScale();
    // The player's UI scale replaces the automatic one, still keeping the
    // picture at least HUD_MIN_SCALED_HEIGHT HUD pixels high.
    const int32 lUiScale = Settings().lUiScale;
    if (lUiScale != UI_SCALE_AUTO) {
        const float fChosen = static_cast<float>(lUiScale) / 100.0f;
        return SDL_max(SDL_min(fChosen, fPictureHeight / HUD_MIN_SCALED_HEIGHT), 0.25f);
    }
    if (!pWindow)
        return 1.0f;
    float fScale = SDL_GetWindowDisplayScale(pWindow);
    if (!(fScale > 0.0f))
        fScale = SDL_GetWindowPixelDensity(pWindow);
    if (!(fScale > 0.0f))
        fScale = 1.0f;
    fScale = SDL_max(fScale, fPictureHeight / 1080.0f);
    fScale = SDL_min(fScale, fPictureHeight / HUD_MIN_SCALED_HEIGHT);
    return SDL_max(fScale, 1.0f);
}

// Where the picture lies in the window, in the window's pixels.
static bool WindowPicture(float *pRect)
{
    int iWindowWidth = 0;
    int iWindowHeight = 0;
    if (!s_pViewWindow || !SDL_GetWindowSizeInPixels(s_pViewWindow, &iWindowWidth, &iWindowHeight) ||
        iWindowWidth <= 0 || iWindowHeight <= 0) {
        // Offscreen: the window the settings ask for.
        iWindowWidth = Settings().lWindowWidth;
        iWindowHeight = Settings().lWindowHeight;
    }
    if (iWindowWidth <= 0 || iWindowHeight <= 0)
        return false;
    GpuPictureRect(static_cast<float>(iWindowWidth), static_cast<float>(iWindowHeight), pRect);
    return pRect[2] > 0.0f && pRect[3] > 0.0f;
}

float GpuPixelsPerWindowPixel()
{
    float Rect[4];
    return WindowPicture(Rect) ? static_cast<float>(s_View.lHeight) / Rect[3] : 1.0f;
}

bool GpuHudArea(float *pfLeft, float *pfWidth, float *pfPixelsW, float *pfPixelsH)
{
    GpuUpdateUiScale();
    float Rect[4];
    if (!WindowPicture(Rect))
        return false;
    const float fScale = HudPixelScale(s_pViewWindow, Rect[3]);
    const float fEdge = PortHudEdgeShift();
    *pfLeft = -fEdge;
    *pfWidth = static_cast<float>(GPU_TARGET_WIDTH) + 2.0f * fEdge;
    *pfPixelsW = SDL_floorf(Rect[2] / fScale * *pfWidth / s_View.fWidth + 0.5f);
    *pfPixelsH = SDL_floorf(Rect[3] / fScale + 0.5f);
    return true;
}

void GpuScreenToClip(float *pScreenToClip, float fOriginX, float fOriginY)
{
    SDL_memset(pScreenToClip, 0, 16 * sizeof(float));
    pScreenToClip[0] = 2.0f / s_View.fWidth;
    pScreenToClip[5] = -2.0f / GPU_TARGET_HEIGHT;
    pScreenToClip[10] = 1.0f;
    pScreenToClip[12] = -2.0f * (fOriginX + s_View.fLeft) / s_View.fWidth - 1.0f;
    pScreenToClip[13] = 2.0f * fOriginY / GPU_TARGET_HEIGHT + 1.0f;
    pScreenToClip[15] = 1.0f;
}

void GpuWidenScreenEdges(float *pfLeft, float *pfRight)
{
    if (!s_View.bWide)
        return;
    if (*pfLeft <= 0.0f)
        *pfLeft = s_View.fLeft;
    if (*pfRight >= static_cast<float>(GPU_TARGET_WIDTH))
        *pfRight = s_View.fLeft + s_View.fWidth;
}

void GpuScissorRect(int32 lLeft, int32 lTop, int32 lRight, int32 lBottom, bool bWiden, SDL_Rect *pRect)
{
    float fLeft = static_cast<float>(lLeft);
    float fRight = static_cast<float>(lRight);
    if (bWiden)
        GpuWidenScreenEdges(&fLeft, &fRight);
    int32 lX0 = static_cast<int32>(SDL_floorf((fLeft - s_View.fLeft) * s_View.fScaleX + 0.5f));
    int32 lX1 = static_cast<int32>(SDL_floorf((fRight - s_View.fLeft) * s_View.fScaleX + 0.5f));
    int32 lY0 = static_cast<int32>(static_cast<float>(lTop) * s_View.fScaleY);
    int32 lY1 = static_cast<int32>(static_cast<float>(lBottom) * s_View.fScaleY);
    lX0 = SDL_clamp(lX0, 0, static_cast<int32>(s_View.lWidth));
    lX1 = SDL_clamp(lX1, 0, static_cast<int32>(s_View.lWidth));
    lY0 = SDL_clamp(lY0, 0, static_cast<int32>(s_View.lHeight));
    lY1 = SDL_clamp(lY1, 0, static_cast<int32>(s_View.lHeight));
    pRect->x = lX0;
    pRect->y = lY0;
    pRect->w = SDL_max(lX1 - lX0, 0);
    pRect->h = SDL_max(lY1 - lY0, 0);
}

static SGpuFeaturesSDL s_Features = { true, true, true };

const SGpuFeaturesSDL &GpuFeatures()
{
    return s_Features;
}

SDL_GPUGraphicsPipeline *GpuCreateGraphicsPipeline(SDL_GPUDevice *pDevice, const SDL_GPUGraphicsPipelineCreateInfo *pInfo)
{
    const uint64 lStart = SDL_GetPerformanceCounter();
    SDL_GPUGraphicsPipeline *pPipeline = SDL_CreateGPUGraphicsPipeline(pDevice, pInfo);
    DebugStatsAddFirstUse(DEBUG_FIRST_USE_PIPELINE, lStart, 0);
    return pPipeline;
}

void GpuVertexAttribute(SDL_GPUVertexAttribute *pAttribute, uint32 lLocation, SDL_GPUVertexElementFormat Format, uint32 lOffset)
{
    SDL_zerop(pAttribute);
    pAttribute->location = lLocation;
    pAttribute->format = Format;
    pAttribute->offset = lOffset;
}

void GpuSetVertexInput(SDL_GPUGraphicsPipelineCreateInfo *pInfo, SDL_GPUVertexBufferDescription *pBuffer, uint32 lPitch,
    const SDL_GPUVertexAttribute *pAttributes, uint32 lNrAttributes)
{
    SDL_zerop(pBuffer);
    pBuffer->pitch = lPitch;
    pBuffer->input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    pInfo->vertex_input_state.vertex_buffer_descriptions = pBuffer;
    pInfo->vertex_input_state.num_vertex_buffers = 1;
    pInfo->vertex_input_state.vertex_attributes = pAttributes;
    pInfo->vertex_input_state.num_vertex_attributes = lNrAttributes;
}

void GpuSamplerInfo(SDL_GPUSamplerCreateInfo *pInfo, bool bLinear, SDL_GPUSamplerAddressMode Mode)
{
    SDL_zerop(pInfo);
    pInfo->min_filter = bLinear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
    pInfo->mag_filter = pInfo->min_filter;
    pInfo->mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    pInfo->address_mode_u = Mode;
    pInfo->address_mode_v = Mode;
    pInfo->address_mode_w = Mode;
}

SDL_GPUTexture *GpuCreateTexture2D(SDL_GPUDevice *pDevice, uint32 lWidth, uint32 lHeight, uint32 lLevels)
{
    return GpuCreateTexture2DFormat(pDevice, lWidth, lHeight, lLevels, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
}

SDL_GPUTexture *GpuCreateTexture2DFormat(SDL_GPUDevice *pDevice, uint32 lWidth, uint32 lHeight, uint32 lLevels, SDL_GPUTextureFormat Format)
{
    SDL_GPUTextureCreateInfo Info;
    SDL_zero(Info);
    Info.type = SDL_GPU_TEXTURETYPE_2D;
    Info.format = Format;
    Info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    Info.width = lWidth;
    Info.height = lHeight;
    Info.layer_count_or_depth = 1;
    Info.num_levels = lLevels;
    return SDL_CreateGPUTexture(pDevice, &Info);
}

SDL_GPUTransferBuffer *GpuCreateUploadBuffer(SDL_GPUDevice *pDevice, const void *pData, uint32 lSize)
{
    SDL_GPUTransferBufferCreateInfo Info;
    SDL_zero(Info);
    Info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    Info.size = lSize;
    SDL_GPUTransferBuffer *pTransfer = SDL_CreateGPUTransferBuffer(pDevice, &Info);
    if (!pTransfer)
        return 0;
    void *pMapped = SDL_MapGPUTransferBuffer(pDevice, pTransfer, false);
    if (!pMapped) {
        SDL_ReleaseGPUTransferBuffer(pDevice, pTransfer);
        return 0;
    }
    SDL_memcpy(pMapped, pData, lSize);
    SDL_UnmapGPUTransferBuffer(pDevice, pTransfer);
    return pTransfer;
}

void GpuUploadTextureLevel(SDL_GPUCopyPass *pCopy, SDL_GPUTransferBuffer *pTransfer, uint32 lOffset, SDL_GPUTexture *pTexture, uint32 lLevel,
    uint32 lLayer, uint32 lWidth, uint32 lHeight, uint32 lRowTexels, uint32 lRows)
{
    SDL_GPUTextureTransferInfo Source;
    SDL_zero(Source);
    Source.transfer_buffer = pTransfer;
    Source.offset = lOffset;
    Source.pixels_per_row = lRowTexels ? lRowTexels : lWidth;
    Source.rows_per_layer = lRows ? lRows : lHeight;
    SDL_GPUTextureRegion Region;
    SDL_zero(Region);
    Region.texture = pTexture;
    Region.mip_level = lLevel;
    Region.layer = lLayer;
    Region.w = lWidth;
    Region.h = lHeight;
    Region.d = 1;
    SDL_UploadToGPUTexture(pCopy, &Source, &Region, false);
}

static SDL_GPUTexture *CreateTarget(SDL_GPUDevice *pDevice, SDL_GPUTextureFormat Format, SDL_GPUTextureUsageFlags Usage,
    SDL_GPUSampleCount Samples = SDL_GPU_SAMPLECOUNT_1)
{
    SDL_GPUTextureCreateInfo Info;
    SDL_zero(Info);
    Info.type = SDL_GPU_TEXTURETYPE_2D;
    Info.format = Format;
    Info.usage = Usage;
    Info.sample_count = Samples;
    Info.width = s_View.lWidth;
    Info.height = s_View.lHeight;
    Info.layer_count_or_depth = 1;
    Info.num_levels = 1;
    return SDL_CreateGPUTexture(pDevice, &Info);
}

// A new texture holds whatever its memory held before, and the game presents
// its picture for many frames while it boots without drawing into it. After
// Play that memory is often the launcher's Silverballer render, freed a moment
// earlier (in fullscreen, coloured blocks), so the targets start black.
static void ClearTargets(SGpuSDL *pGpu)
{
    SDL_GPUCommandBuffer *pCommands = SDL_AcquireGPUCommandBuffer(pGpu->pDevice);
    if (!pCommands)
        return;
    SDL_GPUTexture *const apTargets[] = { pGpu->pColorTarget, pGpu->pTempTarget, pGpu->pCopyTarget };
    for (SDL_GPUTexture *pTarget : apTargets) {
        SDL_GPUColorTargetInfo Color;
        SDL_zero(Color);
        Color.texture = pTarget;
        Color.clear_color.a = 1.0f;
        Color.load_op = SDL_GPU_LOADOP_CLEAR;
        Color.store_op = SDL_GPU_STOREOP_STORE;
        if (SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0))
            SDL_EndGPURenderPass(pPass);
    }
    SDL_SubmitGPUCommandBuffer(pCommands);
}

static void ReleaseTarget(SGpuSDL *pGpu, SDL_GPUTexture **ppTexture)
{
    if (*ppTexture)
        SDL_ReleaseGPUTexture(pGpu->pDevice, *ppTexture);
    *ppTexture = 0;
}

static bool CreateTargets(SGpuSDL *pGpu)
{
    const SDL_GPUTextureUsageFlags ColorUsage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    const SDL_GPUTextureUsageFlags DepthUsage =
        SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | (pGpu->bDepthSampler ? SDL_GPU_TEXTUREUSAGE_SAMPLER : 0);
    SDL_GPUTexture *pColor = CreateTarget(pGpu->pDevice, pGpu->ColorFormat, ColorUsage);
    SDL_GPUTexture *pTemp = CreateTarget(pGpu->pDevice, pGpu->ColorFormat, ColorUsage);
    SDL_GPUTexture *pCopy = CreateTarget(pGpu->pDevice, pGpu->ColorFormat, ColorUsage);
    SDL_GPUTexture *pDepth = CreateTarget(pGpu->pDevice, pGpu->DepthFormat, DepthUsage);
    const bool msaa = pGpu->Samples != SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *pMsaaColor = msaa ? CreateTarget(pGpu->pDevice, pGpu->ColorFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, pGpu->Samples) : 0;
    SDL_GPUTexture *pMsaaDepth = msaa ? CreateTarget(pGpu->pDevice, pGpu->DepthFormat, DepthUsage, pGpu->Samples) : 0;
    if (!pColor || !pTemp || !pCopy || !pDepth || (msaa && (!pMsaaColor || !pMsaaDepth))) {
        SDL_Log("render targets %u x %u: %s", GpuView().lWidth, GpuView().lHeight, SDL_GetError());
        ReleaseTarget(pGpu, &pColor);
        ReleaseTarget(pGpu, &pTemp);
        ReleaseTarget(pGpu, &pCopy);
        ReleaseTarget(pGpu, &pDepth);
        ReleaseTarget(pGpu, &pMsaaColor);
        ReleaseTarget(pGpu, &pMsaaDepth);
        return false;
    }
    pGpu->pColorTarget = pColor;
    pGpu->pTempTarget = pTemp;
    pGpu->pCopyTarget = pCopy;
    pGpu->pDepthTarget = pDepth;
    pGpu->pMsaaColor = pMsaaColor;
    pGpu->pMsaaDepth = pMsaaDepth;
    ClearTargets(pGpu);
    return true;
}

static void ReleaseTargets(SGpuSDL *pGpu)
{
    ReleaseTarget(pGpu, &pGpu->pColorTarget);
    ReleaseTarget(pGpu, &pGpu->pTempTarget);
    ReleaseTarget(pGpu, &pGpu->pCopyTarget);
    ReleaseTarget(pGpu, &pGpu->pDepthTarget);
    ReleaseTarget(pGpu, &pGpu->pMsaaColor);
    ReleaseTarget(pGpu, &pGpu->pMsaaDepth);
    ReleaseTarget(pGpu, &pGpu->pReflectTarget);
    ReleaseTarget(pGpu, &pGpu->pReflectDepthTarget);
}

static bool SameView(const SGpuViewSDL &A, const SGpuViewSDL &B)
{
    return A.lWidth == B.lWidth && A.lHeight == B.lHeight && A.fDisplayAspect == B.fDisplayAspect;
}

// A picture size whose targets could not be created, not tried again until
// the window asks for another.
static SGpuViewSDL s_FailedView;
static bool s_bHaveFailedView;

bool GpuFollowWindow(SGpuSDL *pGpu)
{
    int iWidth = 0;
    int iHeight = 0;
    if (!pGpu->bSwapchain || !SDL_GetWindowSizeInPixels(pGpu->pWindow, &iWidth, &iHeight) || iWidth <= 0 || iHeight <= 0)
        return false;
    const SGpuViewSDL Previous = s_View;
    ComputeView(pGpu->pWindow);
    if (SameView(s_View, Previous))
        return false;
    if (s_bHaveFailedView && SameView(s_View, s_FailedView)) {
        s_View = Previous;
        return false;
    }
    SDL_GPUTexture *apOld[] = { pGpu->pColorTarget, pGpu->pTempTarget, pGpu->pCopyTarget, pGpu->pDepthTarget, pGpu->pMsaaColor, pGpu->pMsaaDepth };
    // The new targets are made before the old ones go, so a size that cannot
    // be created leaves the picture as it was.
    if (!CreateTargets(pGpu)) {
        s_FailedView = s_View;
        s_bHaveFailedView = true;
        s_View = Previous;
        return false;
    }
    s_bHaveFailedView = false;
    EnhanceResolveFxaa(pGpu, true);
    SDL_WaitForGPUIdle(pGpu->pDevice);
    for (SDL_GPUTexture *&pOld : apOld)
        ReleaseTarget(pGpu, &pOld);
    ReleaseTarget(pGpu, &pGpu->pReflectTarget);
    ReleaseTarget(pGpu, &pGpu->pReflectDepthTarget);
    SDL_Log("picture %u x %u%s", s_View.lWidth, s_View.lHeight, s_View.bWide ? " (widescreen)" : "");
    return true;
}

SDL_GPUTexture *GpuReflectTarget(SGpuSDL *pGpu)
{
    if (!pGpu->pReflectTarget)
        pGpu->pReflectTarget = CreateTarget(pGpu->pDevice, pGpu->ColorFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    return pGpu->pReflectTarget;
}

SDL_GPUTexture *GpuReflectDepthTarget(SGpuSDL *pGpu)
{
    if (!pGpu->pReflectDepthTarget)
        pGpu->pReflectDepthTarget = CreateTarget(pGpu->pDevice, pGpu->DepthFormat, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, pGpu->Samples);
    return pGpu->pReflectDepthTarget;
}

// The movie player stages one decoded RGBA frame per game frame. The next
// GpuEndFrame uploads it and composites it instead of the scene target, so the
// whole present stays in the renderer's command buffer.
static uint8 *s_pMoviePixels;
static uint32 s_lMoviePixelsSize;
static uint32 s_lMovieWidth;
static uint32 s_lMovieHeight;
static bool s_bMovieFramePending;
static SMovieBorders s_movieBorders;
static int s_movieMatte = -1;
static bool s_bMovieActive;
static SDL_GPUTexture *s_pMovieTexture;
// The window-sized frame of an overlay capture (OverlayCaptureTarget).
static SDL_GPUTexture *s_pOverlayCapture;
static uint32 s_lOverlayWidth;
static uint32 s_lOverlayHeight;
static uint32 s_lMovieTextureWidth;
static uint32 s_lMovieTextureHeight;

void GpuMovieFrame(const void *pPixels, uint32 lWidth, uint32 lHeight, SMovieBorders borders)
{
    if (!pPixels || !lWidth || !lHeight)
        return;
    const uint32 lSize = lWidth * lHeight * BYTES_PER_PIXEL;
    if (lSize > s_lMoviePixelsSize) {
        SDL_free(s_pMoviePixels);
        s_pMoviePixels = static_cast<uint8 *>(SDL_malloc(lSize));
        s_lMoviePixelsSize = s_pMoviePixels ? lSize : 0;
    }
    if (!s_pMoviePixels)
        return;
    SDL_memcpy(s_pMoviePixels, pPixels, lSize);
    if (lWidth != s_lMovieWidth || lHeight != s_lMovieHeight)
        s_movieMatte = -1;
    if (Settings().bFillMovies && !borders.top && !borders.bottom) {
        if (s_movieMatte < 0)
            s_movieMatte = MovieMatte(s_pMoviePixels, lWidth, lHeight);
        borders = { s_movieMatte, s_movieMatte };
    }
    s_movieBorders = borders;
    s_lMovieWidth = lWidth;
    s_lMovieHeight = lHeight;
    s_bMovieFramePending = true;
}

bool GpuMovieActive()
{
    return s_bMovieActive || s_bMovieFramePending;
}

void GpuMovieStop()
{
    s_movieMatte = -1;
    s_bMovieActive = false;
    s_bMovieFramePending = false;
}

static void GpuMovieUpload(SGpuSDL *pGpu)
{
    if (!s_bMovieFramePending || !pGpu->pDevice || !pGpu->pCommands)
        return;
    if (!s_pMovieTexture || s_lMovieTextureWidth != s_lMovieWidth || s_lMovieTextureHeight != s_lMovieHeight) {
        if (s_pMovieTexture) {
            SDL_ReleaseGPUTexture(pGpu->pDevice, s_pMovieTexture);
            s_pMovieTexture = 0;
        }
        s_pMovieTexture = GpuCreateTexture2D(pGpu->pDevice, s_lMovieWidth, s_lMovieHeight, 1);
        s_lMovieTextureWidth = s_lMovieWidth;
        s_lMovieTextureHeight = s_lMovieHeight;
    }
    if (!s_pMovieTexture) {
        s_bMovieFramePending = false;
        return;
    }
    SDL_GPUTransferBuffer *pTransfer = GpuCreateUploadBuffer(pGpu->pDevice, s_pMoviePixels, s_lMovieWidth * s_lMovieHeight * BYTES_PER_PIXEL);
    if (!pTransfer) {
        s_bMovieFramePending = false;
        return;
    }
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pGpu->pCommands);
    GpuUploadTextureLevel(pCopy, pTransfer, 0, s_pMovieTexture, 0, 0, s_lMovieWidth, s_lMovieHeight);
    SDL_EndGPUCopyPass(pCopy);
    SDL_ReleaseGPUTransferBuffer(pGpu->pDevice, pTransfer);
    s_bMovieFramePending = false;
    s_bMovieActive = true;
}

// The launcher's window and device, claimed for each other, which the game
// keeps instead of opening a second window.
static SDL_GPUDevice *s_pAdoptedDevice;
static SDL_Window *s_pAdoptedWindow;

#if defined(SDL_PLATFORM_EMSCRIPTEN)
SDL_GPUDevice *GpuCreateDevice()
{
    SDL_PropertiesID Props = SDL_CreateProperties();
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_WGSL_BOOLEAN, true);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, true);
    SDL_SetStringProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "webgpu");
    SDL_GPUDevice *pDevice = SDL_CreateGPUDeviceWithProperties(Props);
    SDL_DestroyProperties(Props);
    if (pDevice)
        SDL_Log("GPU: %s", SDL_GetGPUDeviceDriver(pDevice));
    return pDevice;
}
#else
// The optional Vulkan features SDL asks for unless told not to, as bits of
// the ones a device is made without. GpuCreateDevice drops them in the order
// of these values: a missing anisotropy only softens distant textures, a
// missing clip distance moves mirrors to an oblique projection, and a missing
// depth clamp clips what lies past the far plane. SDL also asks for
// first-instance indirect draws, which the game never makes, so it never
// does here.
enum EGpuWithoutSDL {
    GPU_WITHOUT_ANISOTROPY = 1,
    GPU_WITHOUT_CLIP_DISTANCE = 2,
    GPU_WITHOUT_DEPTH_CLAMP = 4,
    GPU_WITHOUT_ALL = 7
};

// OPENBLOOD_GPU_WITHOUT names features to make the device without even where
// the GPU has them ("anisotropy,clip,clamp"), to try the fallbacks on a PC.
static uint32 GpuForcedWithout()
{
    const char *pszWithout = SDL_getenv("OPENBLOOD_GPU_WITHOUT");
    uint32 lWithout = 0;
    if (pszWithout && SDL_strstr(pszWithout, "aniso"))
        lWithout |= GPU_WITHOUT_ANISOTROPY;
    if (pszWithout && SDL_strstr(pszWithout, "clip"))
        lWithout |= GPU_WITHOUT_CLIP_DISTANCE;
    if (pszWithout && SDL_strstr(pszWithout, "clamp"))
        lWithout |= GPU_WITHOUT_DEPTH_CLAMP;
    return lWithout;
}

// pszDriver 0: the one SDL picks (SDL_GPU_DRIVER, else its own order).
static SDL_GPUDevice *GpuCreateDeviceWithout(const char *pszDriver, uint32 lWithout)
{
    SDL_PropertiesID Props = SDL_CreateProperties();
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, true);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false);
    if (pszDriver)
        SDL_SetStringProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, pszDriver);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN, (lWithout & GPU_WITHOUT_ANISOTROPY) == 0);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, (lWithout & GPU_WITHOUT_CLIP_DISTANCE) == 0);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN, (lWithout & GPU_WITHOUT_DEPTH_CLAMP) == 0);
    SDL_SetBooleanProperty(Props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
    SDL_GPUDevice *pDevice = SDL_CreateGPUDeviceWithProperties(Props);
    SDL_DestroyProperties(Props);
    return pDevice;
}

// The device with the most optional features the GPU has, and in s_Features
// the ones it was made with. SDL cannot say which features a GPU lacks
// without a device, so each combination is tried in turn: a GPU with all of
// them takes the first.
static SDL_GPUDevice *GpuCreateDeviceWithFeatures(const char *pszDriver)
{
    const uint32 lForced = GpuForcedWithout();
    for (uint32 lWithout = 0; lWithout <= GPU_WITHOUT_ALL; lWithout++) {
        if ((lWithout & lForced) != lForced)
            continue;
        SDL_GPUDevice *pDevice = GpuCreateDeviceWithout(pszDriver, lWithout);
        if (!pDevice)
            continue;
        s_Features.bAnisotropy = (lWithout & GPU_WITHOUT_ANISOTROPY) == 0;
        s_Features.bClipDistance = (lWithout & GPU_WITHOUT_CLIP_DISTANCE) == 0;
        s_Features.bDepthClamp = (lWithout & GPU_WITHOUT_DEPTH_CLAMP) == 0;
        if (lWithout)
            SDL_Log("GPU: made without%s%s%s", s_Features.bAnisotropy ? "" : " anisotropic filtering",
                s_Features.bClipDistance ? "" : " clip distances", s_Features.bDepthClamp ? "" : " depth clamping");
        return pDevice;
    }
    return 0;
}

SDL_GPUDevice *GpuCreateDevice()
{
    // display.graphics_api asks SDL for one API, unless SDL_GPU_DRIVER in the
    // environment already does. Auto asks for Vulkan first (SDL alone would
    // take Direct3D 12 on Windows), then whatever SDL finds: Direct3D 12 on
    // Windows, Metal on Apple devices. An API that cannot be had falls back
    // to that.
    static const char *const s_apszDrivers[GRAPHICS_API_COUNT] = { "vulkan", "vulkan", "direct3d12" };
    const int32 lApi = SDL_clamp(Settings().lGraphicsApi, 0, GRAPHICS_API_COUNT - 1);
    SDL_GPUDevice *pDevice = 0;
    if (!SDL_getenv("SDL_GPU_DRIVER")) {
        pDevice = GpuCreateDeviceWithFeatures(s_apszDrivers[lApi]);
        if (!pDevice)
            SDL_Log("GPU: %s unavailable (%s); choosing automatically", s_apszDrivers[lApi], SDL_GetError());
    }
    if (!pDevice)
        pDevice = GpuCreateDeviceWithFeatures(0);
    if (pDevice)
        SDL_Log("GPU: %s", SDL_GetGPUDeviceDriver(pDevice));
    return pDevice;
}
#endif

bool GpuReportUnavailable(const char *pszWhat)
{
    const char *pszError = SDL_GetError();
    SDL_Log("%s: %s", pszWhat, pszError);
    const char *pszDriver = SDL_GetCurrentVideoDriver();
    if (pszDriver && (SDL_strcmp(pszDriver, "offscreen") == 0 || SDL_strcmp(pszDriver, "dummy") == 0))
        return false;
    char szMessage[768];
#if defined(SDL_PLATFORM_WINDOWS)
    static const char s_szApis[] = "Vulkan or Direct3D 12";
#elif defined(SDL_PLATFORM_APPLE)
    static const char s_szApis[] = "Metal";
#else
    static const char s_szApis[] = "Vulkan";
#endif
    SDL_snprintf(szMessage, sizeof(szMessage),
        "Open Blood Money could not start its renderer: no graphics device with %s support was found.\n\n"
        "Install the latest driver for your graphics card. Remote desktop sessions and some virtual machines "
        "have no such device.\n\n(%s: %s)",
        s_szApis, pszWhat, pszError && pszError[0] ? pszError : "no details");
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Open Blood Money", szMessage, 0);
    return true;
}

// The setting is in drawable pixels. SDL sizes a desktop window in screen
// coordinates, which can be points on high-density displays.
static SDL_Point DesktopWindowSize(SDL_DisplayID DisplayId)
{
    const SSettingsSDL &Display = Settings();
    const SDL_DisplayMode *pMode = SDL_GetDesktopDisplayMode(DisplayId);
    const double fDensity = pMode && pMode->pixel_density > 0.0f ? pMode->pixel_density : 1.0;
    const double fWidth = Display.lWindowWidth / fDensity;
    const double fHeight = Display.lWindowHeight / fDensity;
    SDL_Rect Usable;
    double fFit = 1.0;
    if ((SDL_GetDisplayUsableBounds(DisplayId, &Usable) || SDL_GetDisplayBounds(DisplayId, &Usable)) &&
        Usable.w > 0 && Usable.h > 0) {
        // Leave space for the window's title bar and frame.
        const int lFrameHeight = 32;
        const int lFrameWidth = 16;
        fFit = SDL_min(fFit, SDL_max(1, Usable.w - lFrameWidth) / fWidth);
        fFit = SDL_min(fFit, SDL_max(1, Usable.h - lFrameHeight) / fHeight);
    }
    return { SDL_max(1, static_cast<int>(fWidth * fFit)), SDL_max(1, static_cast<int>(fHeight * fFit)) };
}

// A test run renders without ever showing a window or taking the focus. The
// debug server's screenshots read the picture, not the window.
static bool HiddenWindow()
{
    return !DISPLAY_FULLSCREEN_ONLY && EnvironmentNumber("OPENBLOOD_HIDDEN_WINDOW", 0) != 0;
}

SDL_Window *GpuCreateWindow()
{
    const SDL_DisplayID DisplayId = SDL_GetPrimaryDisplay();
    const char *pszTitle = SDL_GetAppMetadataProperty(SDL_PROP_APP_METADATA_NAME_STRING);
    if (DISPLAY_FULLSCREEN_ONLY) {
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        const SDL_DisplayMode *pMode = SDL_GetDesktopDisplayMode(DisplayId);
        const int lWidth = pMode ? SDL_max(pMode->w, pMode->h) : Settings().lWindowWidth;
        const int lHeight = pMode ? SDL_min(pMode->w, pMode->h) : Settings().lWindowHeight;
        SDL_Window *pWindow = SDL_CreateWindow(pszTitle, lWidth, lHeight,
            SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (pWindow)
            SDL_SyncWindow(pWindow);
        return pWindow;
    }
    const SDL_Point Size = DesktopWindowSize(DisplayId);
    SDL_WindowFlags lFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (DISPLAY_FILLS_PAGE)
        lFlags |= SDL_WINDOW_FILL_DOCUMENT;
    if (HiddenWindow())
        lFlags |= SDL_WINDOW_HIDDEN;
    SDL_Window *pWindow = SDL_CreateWindow(pszTitle, Size.x, Size.y, lFlags);
    if (pWindow && Settings().lWindowMode != WINDOW_MODE_WINDOWED)
        GpuApplyDisplaySettings(0, pWindow);
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
    // The Cocoa window setter replaces the application's Dock icon. Use the
    // bundle's native appearance variants when launched from OpenBloodMoney.app.
    bool bUseWindowIcon = pWindow != 0;
#if defined(SDL_PLATFORM_MACOS)
    const char *pBasePath = SDL_GetBasePath();
    bUseWindowIcon = bUseWindowIcon && (!pBasePath || !SDL_strstr(pBasePath, ".app/Contents/Resources/"));
#endif
    if (bUseWindowIcon) {
        SDL_IOStream *pPNG = SDL_IOFromConstMem(OpenBloodMoneyWindow, sizeof(OpenBloodMoneyWindow) - 1);
        SDL_Surface *pIcon = pPNG ? SDL_LoadPNG_IO(pPNG, true) : 0;
        if (pIcon) {
            SDL_SetWindowIcon(pWindow, pIcon);
            SDL_DestroySurface(pIcon);
        }
    }
#endif
    return pWindow;
}

void GpuAdoptWindow(SDL_GPUDevice *pDevice, SDL_Window *pWindow)
{
    s_pAdoptedDevice = pDevice;
    s_pAdoptedWindow = pWindow;
}

static SDL_GPUPresentMode UnsyncedPresentMode(SDL_GPUDevice *pDevice, SDL_Window *pWindow)
{
    if (SDL_WindowSupportsGPUPresentMode(pDevice, pWindow, SDL_GPU_PRESENTMODE_MAILBOX))
        return SDL_GPU_PRESENTMODE_MAILBOX;
    if (SDL_WindowSupportsGPUPresentMode(pDevice, pWindow, SDL_GPU_PRESENTMODE_IMMEDIATE))
        return SDL_GPU_PRESENTMODE_IMMEDIATE;
    return SDL_GPU_PRESENTMODE_VSYNC;
}

bool GpuCanDisableVSync(SDL_GPUDevice *pDevice, SDL_Window *pWindow)
{
    return UnsyncedPresentMode(pDevice, pWindow) != SDL_GPU_PRESENTMODE_VSYNC;
}

bool GpuVSyncWanted()
{
    return Settings().bVSync && !DeterministicSDL();
}

bool GpuSwapchainPaces(const SGpuSDL *pGpu, uint32 lFrameRate)
{
    if (!pGpu->bPresented || !GpuVSyncWanted())
        return false;
    const SDL_DisplayMode *pMode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(pGpu->pWindow));
    // A rate within a hertz of the refresh is the refresh (59.94 Hz panels).
    return pMode && pMode->refresh_rate > 0.0f && static_cast<float>(lFrameRate) + 1.0f >= pMode->refresh_rate;
}

void GpuApplyDisplaySettings(SDL_GPUDevice *pDevice, SDL_Window *pWindow)
{
    const SSettingsSDL &Display = Settings();
    // Entering fullscreen would show the window.
    if (HiddenWindow()) {
        GpuApplyPresentMode(pDevice, pWindow);
        return;
    }
    if (DISPLAY_FULLSCREEN_ONLY) {
        SDL_SetWindowFullscreenMode(pWindow, 0);
        SDL_SetWindowFullscreen(pWindow, true);
    } else if (Display.lWindowMode == WINDOW_MODE_WINDOWED && DISPLAY_FILLS_PAGE) {
        SDL_SetWindowFullscreen(pWindow, false);
        SDL_SetWindowFillDocument(pWindow, true);
    } else if (Display.lWindowMode == WINDOW_MODE_WINDOWED) {
        SDL_DisplayID DisplayId = SDL_GetDisplayForWindow(pWindow);
        const SDL_Point Size = DesktopWindowSize(DisplayId ? DisplayId : SDL_GetPrimaryDisplay());
        bool bWasFullscreen = (SDL_GetWindowFlags(pWindow) & SDL_WINDOW_FULLSCREEN) != 0;
        int iWidth = 0;
        int iHeight = 0;
        SDL_GetWindowSize(pWindow, &iWidth, &iHeight);
        SDL_SetWindowFullscreen(pWindow, false);
        if (bWasFullscreen || iWidth != Size.x || iHeight != Size.y) {
            SDL_SetWindowSize(pWindow, Size.x, Size.y);
            SDL_SetWindowPosition(pWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
    } else {
        // Borderless covers the desktop at its own resolution; fullscreen
        // switches the display to the chosen mode, or keeps the desktop's.
        SDL_DisplayMode Mode;
        const SDL_DisplayMode *pMode = 0;
        if (Display.lWindowMode == WINDOW_MODE_FULLSCREEN) {
            SDL_DisplayID Screen = SDL_GetDisplayForWindow(pWindow);
            if (Display.lFullscreenWidth > 0 &&
                SDL_GetClosestFullscreenDisplayMode(Screen, Display.lFullscreenWidth, Display.lFullscreenHeight, Display.fFullscreenRefresh, true, &Mode))
                pMode = &Mode;
            else
                pMode = SDL_GetDesktopDisplayMode(Screen);
        }
        SDL_SetWindowFullscreenMode(pWindow, pMode);
        SDL_SetWindowFullscreen(pWindow, true);
    }
    SDL_SyncWindow(pWindow);
    GpuApplyPresentMode(pDevice, pWindow);
}

void GpuApplyPresentMode(SDL_GPUDevice *pDevice, SDL_Window *pWindow)
{
    if (!pDevice || !pWindow)
        return;
    const SDL_GPUPresentMode Mode = GpuVSyncWanted() ? SDL_GPU_PRESENTMODE_VSYNC : UnsyncedPresentMode(pDevice, pWindow);
    SDL_SetGPUSwapchainParameters(pDevice, pWindow, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, Mode);
}

bool GpuOpen(SGpuSDL *pGpu)
{
    SDL_zerop(pGpu);
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        SDL_Log("SDL video: %s", SDL_GetError());
        return false;
    }
    if (s_pAdoptedDevice) {
        pGpu->pDevice = s_pAdoptedDevice;
        pGpu->pWindow = s_pAdoptedWindow;
        pGpu->bSwapchain = pGpu->pWindow != 0;
        s_pAdoptedDevice = 0;
        s_pAdoptedWindow = 0;
    } else {
        // Without a device the caller reports it (GpuReportUnavailable).
        pGpu->pDevice = GpuCreateDevice();
        if (!pGpu->pDevice)
            return false;
        pGpu->pWindow = GpuCreateWindow();
        if (pGpu->pWindow)
            pGpu->bSwapchain = SDL_ClaimWindowForGPUDevice(pGpu->pDevice, pGpu->pWindow);
    }
    if (!pGpu->bSwapchain) {
        SDL_Log("no swapchain, rendering offscreen only: %s", SDL_GetError());
    } else {
        GpuApplyDisplaySettings(pGpu->pDevice, pGpu->pWindow);
        pGpu->SwapchainFormat = SDL_GetGPUSwapchainTextureFormat(pGpu->pDevice, pGpu->pWindow);
    }
    pGpu->ColorFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUTextureUsageFlags DepthUsage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    pGpu->DepthFormat = ChooseDepthFormat(pGpu->pDevice, DepthUsage);
    pGpu->bDepthSampler = pGpu->DepthFormat != SDL_GPU_TEXTUREFORMAT_INVALID;
    if (!pGpu->bDepthSampler) {
        DepthUsage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        pGpu->DepthFormat = ChooseDepthFormat(pGpu->pDevice, DepthUsage);
        if (pGpu->DepthFormat == SDL_GPU_TEXTUREFORMAT_INVALID)
            pGpu->DepthFormat = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    }
    pGpu->bStencil = pGpu->DepthFormat == SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT || pGpu->DepthFormat == SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
    ComputeView(pGpu->bSwapchain ? pGpu->pWindow : 0);
    pGpu->Samples = SDL_GPU_SAMPLECOUNT_1;
    const int32 aa = Settings().lAntiAliasing;
    if (aa >= ANTI_ALIASING_MSAA_2 && aa < ANTI_ALIASING_COUNT) {
        const int count = 2 << (aa - ANTI_ALIASING_MSAA_2);
#if !defined(SDL_PLATFORM_EMSCRIPTEN)
        static constexpr SDL_GPUSampleCount modes[] = { SDL_GPU_SAMPLECOUNT_2, SDL_GPU_SAMPLECOUNT_4, SDL_GPU_SAMPLECOUNT_8 };
        const SDL_GPUSampleCount samples = modes[aa - ANTI_ALIASING_MSAA_2];
        if (pGpu->bDepthSampler && SDL_GPUTextureSupportsSampleCount(pGpu->pDevice, pGpu->ColorFormat, samples) &&
            SDL_GPUTextureSupportsSampleCount(pGpu->pDevice, pGpu->DepthFormat, samples))
            pGpu->Samples = samples;
#endif
        if (pGpu->Samples == SDL_GPU_SAMPLECOUNT_1)
            SDL_Log("%dx MSAA unavailable, anti-aliasing off", count);
        else
            SDL_Log("%dx MSAA enabled", count);
    }
    if (!CreateTargets(pGpu)) {
        if (pGpu->Samples == SDL_GPU_SAMPLECOUNT_1)
            return false;
        SDL_Log("MSAA allocation failed, anti-aliasing off");
        pGpu->Samples = SDL_GPU_SAMPLECOUNT_1;
        if (!CreateTargets(pGpu))
            return false;
    }
    pGpu->pszCaptureDirectory = SDL_getenv("OPENBLOOD_CAPTURE_DIR");
    pGpu->lCaptureEvery = EnvironmentNumber("OPENBLOOD_CAPTURE_EVERY", CAPTURE_EVERY_DEFAULT);
    pGpu->lCaptureLimit = EnvironmentNumber("OPENBLOOD_CAPTURE_LIMIT", CAPTURE_LIMIT_DEFAULT);
    // Ring mode keeps only the last N frames, so a one-frame flash can be
    // caught without knowing when it happens.
    pGpu->lCaptureRing = EnvironmentNumber("OPENBLOOD_CAPTURE_RING", 0);
    if (pGpu->pszCaptureDirectory)
        SDL_CreateDirectory(pGpu->pszCaptureDirectory);
    if (pGpu->bSwapchain) {
        DebugUiInitialize(pGpu->pDevice, pGpu->pWindow, pGpu->SwapchainFormat);
        LauncherSettingsInitialize(pGpu->pDevice, pGpu->pWindow, pGpu->SwapchainFormat);
    } else
        DebugUiInitialize(0, 0, SDL_GPU_TEXTUREFORMAT_INVALID);
    SDL_Log("GPU driver %s, depth format %d, picture %u x %u%s", SDL_GetGPUDeviceDriver(pGpu->pDevice), pGpu->DepthFormat, s_View.lWidth,
        s_View.lHeight, s_View.bWide ? " (widescreen)" : "");
    return true;
}

void GpuClose(SGpuSDL *pGpu)
{
    if (!pGpu->pDevice)
        return;
    SDL_WaitForGPUIdle(pGpu->pDevice);
    LauncherSettingsShutdown();
    DebugUiShutdown();
    GpuMovieStop();
    if (s_pMovieTexture) {
        SDL_ReleaseGPUTexture(pGpu->pDevice, s_pMovieTexture);
        s_pMovieTexture = 0;
        s_lMovieTextureWidth = 0;
        s_lMovieTextureHeight = 0;
    }
    SDL_free(s_pMoviePixels);
    s_pMoviePixels = 0;
    s_lMoviePixelsSize = 0;
    ReleaseTargets(pGpu);
    if (s_pOverlayCapture) {
        SDL_ReleaseGPUTexture(pGpu->pDevice, s_pOverlayCapture);
        s_pOverlayCapture = 0;
    }
    if (pGpu->bSwapchain)
        SDL_ReleaseWindowFromGPUDevice(pGpu->pDevice, pGpu->pWindow);
    SDL_DestroyWindow(pGpu->pWindow);
    if (s_pViewWindow == pGpu->pWindow)
        s_pViewWindow = 0;
    SDL_DestroyGPUDevice(pGpu->pDevice);
    SDL_zerop(pGpu);
}

SDL_GPUCommandBuffer *GpuBeginFrame(SGpuSDL *pGpu)
{
    SDL_assert(SDL_IsMainThread());
    pGpu->pCommands = SDL_AcquireGPUCommandBuffer(pGpu->pDevice);
    return pGpu->pCommands;
}

// Fits the picture's aspect ratio into the window with pillarbox/letterbox bars
// if the window is resized to a different shape later.
static void PillarboxRect(uint32 lWidth, uint32 lHeight, float fAspect, SDL_GPUBlitRegion *pRegion)
{
    uint32 lFitWidth = static_cast<uint32>(static_cast<float>(lHeight) * fAspect + 0.5f);
    uint32 lFitHeight = lHeight;
    if (lFitWidth > lWidth) {
        lFitWidth = lWidth;
        lFitHeight = static_cast<uint32>(static_cast<float>(lWidth) / fAspect + 0.5f);
    }
    pRegion->x = (lWidth - lFitWidth) / 2;
    pRegion->y = (lHeight - lFitHeight) / 2;
    pRegion->w = lFitWidth;
    pRegion->h = lFitHeight;
}

void GpuPictureRect(float fPixelsW, float fPixelsH, float *pRect)
{
    SDL_GPUBlitRegion Region;
    SDL_zero(Region);
    PillarboxRect(static_cast<uint32>(fPixelsW + 0.5f), static_cast<uint32>(fPixelsH + 0.5f), s_View.fDisplayAspect, &Region);
    pRect[0] = static_cast<float>(Region.x);
    pRect[1] = static_cast<float>(Region.y);
    pRect[2] = static_cast<float>(Region.w);
    pRect[3] = static_cast<float>(Region.h);
}

bool GpuWindowToLogical(SDL_Window *pWindow, float fWindowX, float fWindowY, float *pfX, float *pfY)
{
    int lPointsW = 0;
    int lPointsH = 0;
    int lPixelsW = 0;
    int lPixelsH = 0;
    if (!pWindow || !SDL_GetWindowSize(pWindow, &lPointsW, &lPointsH) || !SDL_GetWindowSizeInPixels(pWindow, &lPixelsW, &lPixelsH) ||
        lPointsW <= 0 || lPointsH <= 0)
        return false;
    const float fX = fWindowX * static_cast<float>(lPixelsW) / static_cast<float>(lPointsW);
    const float fY = fWindowY * static_cast<float>(lPixelsH) / static_cast<float>(lPointsH);
    SDL_GPUBlitRegion Region;
    SDL_zero(Region);
    PillarboxRect(static_cast<uint32>(lPixelsW), static_cast<uint32>(lPixelsH), s_View.fDisplayAspect, &Region);
    if (!Region.w || !Region.h)
        return false;
    const float fU = (fX - static_cast<float>(Region.x)) / static_cast<float>(Region.w);
    const float fV = (fY - static_cast<float>(Region.y)) / static_cast<float>(Region.h);
    if (fU < 0.0f || fU > 1.0f || fV < 0.0f || fV > 1.0f)
        return false;
    *pfX = s_View.fLeft + fU * s_View.fWidth;
    *pfY = fV * static_cast<float>(GPU_TARGET_HEIGHT);
    return true;
}

bool GpuLogicalToWindow(SDL_Window *pWindow, float fX, float fY, float *pfWindowX, float *pfWindowY)
{
    int lPointsW = 0;
    int lPointsH = 0;
    int lPixelsW = 0;
    int lPixelsH = 0;
    if (!pWindow || !SDL_GetWindowSize(pWindow, &lPointsW, &lPointsH) || !SDL_GetWindowSizeInPixels(pWindow, &lPixelsW, &lPixelsH) ||
        lPixelsW <= 0 || lPixelsH <= 0 || s_View.fWidth <= 0.0f)
        return false;
    SDL_GPUBlitRegion Region;
    SDL_zero(Region);
    PillarboxRect(static_cast<uint32>(lPixelsW), static_cast<uint32>(lPixelsH), s_View.fDisplayAspect, &Region);
    if (!Region.w || !Region.h)
        return false;
    const float fU = (fX - s_View.fLeft) / s_View.fWidth;
    const float fV = fY / static_cast<float>(GPU_TARGET_HEIGHT);
    const float fPixelX = static_cast<float>(Region.x) + fU * static_cast<float>(Region.w);
    const float fPixelY = static_cast<float>(Region.y) + fV * static_cast<float>(Region.h);
    *pfWindowX = fPixelX * static_cast<float>(lPointsW) / static_cast<float>(lPixelsW);
    *pfWindowY = fPixelY * static_cast<float>(lPointsH) / static_cast<float>(lPixelsH);
    return true;
}

int32 g_lCaptureBurst;

// The picture (or the movie) into a window-sized texture, with bars.
static void BlitPicture(SGpuSDL *pGpu, SDL_GPUTexture *pDestination, uint32 lWidth, uint32 lHeight)
{
    const bool bMovie = s_bMovieActive && s_pMovieTexture != 0;
    SDL_GPUBlitInfo Blit;
    SDL_zero(Blit);
    Blit.source.texture = bMovie ? s_pMovieTexture : pGpu->pColorTarget;
    Blit.source.w = bMovie ? s_lMovieTextureWidth : s_View.lWidth;
    Blit.source.h = bMovie ? s_lMovieTextureHeight : s_View.lHeight;
    Blit.destination.texture = pDestination;
    const float movieAspect = s_lMovieTextureWidth == 1280 && s_lMovieTextureHeight == 720 ? ASPECT_16_9 : ASPECT_4_3;
    if (bMovie && Settings().bFillMovies && lWidth && lHeight) {
        const float aspect = static_cast<float>(s_lMovieTextureWidth) / s_lMovieTextureHeight;
        MovieFillRect(Blit.source, aspect, s_movieBorders, lWidth, lHeight);
        Blit.destination.w = lWidth;
        Blit.destination.h = lHeight;
    } else {
        PillarboxRect(lWidth, lHeight, bMovie ? movieAspect : s_View.fDisplayAspect, &Blit.destination);
    }
    if (!bMovie) {
        if (lWidth == s_View.lWidth && lHeight == s_View.lHeight && Blit.destination.w == lWidth && Blit.destination.h == lHeight &&
            EnhancePresentFxaa(pGpu, pDestination))
            return;
        EnhanceResolveFxaa(pGpu, false);
        Blit.source.texture = pGpu->pColorTarget;
    }
    Blit.load_op = SDL_GPU_LOADOP_CLEAR;
    Blit.clear_color.a = 1.0f;
    Blit.filter = SDL_GPU_FILTER_LINEAR;
    SDL_BlitGPUTexture(pGpu->pCommands, &Blit);
}

// A window picture GpuRequestWindowPicture asked for: the next composed frame
// is saved here, then s_lWindowPictureDone counts it.
static char s_szWindowPicture[1024];
static uint32 s_lWindowPictureDone;

uint32 GpuRequestWindowPicture(const char *pszPath)
{
    SDL_strlcpy(s_szWindowPicture, pszPath, sizeof(s_szWindowPicture));
    return s_lWindowPictureDone;
}

uint32 GpuWindowPicturesDone()
{
    return s_lWindowPictureDone;
}

// OPENBLOOD_CAPTURE_OVERLAY=1: captures show the window as presented, the
// ImGui overlay (the port's HUD elements, the cheat menu, touch controls)
// included, as do window pictures. The frame is composed in s_pOverlayCapture,
// saved and copied to the window.
static SDL_GPUTexture *OverlayCaptureTarget(SGpuSDL *pGpu, bool bWindowPicture)
{
    static int s_lWanted = -1;
    if (s_lWanted < 0) {
        const char *pszValue = SDL_getenv("OPENBLOOD_CAPTURE_OVERLAY");
        s_lWanted = pszValue && pszValue[0] && SDL_strcmp(pszValue, "0") != 0 ? 1 : 0;
    }
    int lWidth = 0;
    int lHeight = 0;
    if ((!s_lWanted && !bWindowPicture) || !pGpu->bSwapchain || !SDL_GetWindowSizeInPixels(pGpu->pWindow, &lWidth, &lHeight) || lWidth <= 0 || lHeight <= 0)
        return 0;
    if (s_pOverlayCapture && (s_lOverlayWidth != static_cast<uint32>(lWidth) || s_lOverlayHeight != static_cast<uint32>(lHeight))) {
        SDL_ReleaseGPUTexture(pGpu->pDevice, s_pOverlayCapture);
        s_pOverlayCapture = 0;
    }
    if (!s_pOverlayCapture) {
        SDL_GPUTextureCreateInfo Info;
        SDL_zero(Info);
        Info.type = SDL_GPU_TEXTURETYPE_2D;
        Info.format = pGpu->SwapchainFormat;
        Info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        Info.width = static_cast<Uint32>(lWidth);
        Info.height = static_cast<Uint32>(lHeight);
        Info.layer_count_or_depth = 1;
        Info.num_levels = 1;
        s_pOverlayCapture = SDL_CreateGPUTexture(pGpu->pDevice, &Info);
        s_lOverlayWidth = static_cast<uint32>(lWidth);
        s_lOverlayHeight = static_cast<uint32>(lHeight);
    }
    return s_pOverlayCapture;
}

static SDL_GPUTexture *Composite(SGpuSDL *pGpu, SDL_GPUTexture *pComposed)
{
    SDL_GPUTexture *pSwapchain = 0;
    Uint32 lWidth = 0;
    Uint32 lHeight = 0;
    // A hidden, minimised or covered window has no drawable to wait for, so
    // that frame is not presented. Otherwise wait for one: the non-blocking
    // acquire returned none whenever the GPU was a frame behind and dropped
    // that frame's present, which judders. (The freeze it was meant to fix
    // was a command buffer that was never submitted; see 3801b8c88.)
    const SDL_WindowFlags lFlags = SDL_GetWindowFlags(pGpu->pWindow);
    if (lFlags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED))
        return 0;
    const uint64 lAcquireStart = SDL_GetTicksNS();
    const bool bAcquired = SDL_WaitAndAcquireGPUSwapchainTexture(pGpu->pCommands, pGpu->pWindow, &pSwapchain, &lWidth, &lHeight);
    pGpu->lAcquireWaitNS = SDL_GetTicksNS() - lAcquireStart;
    DebugStatsAddSwapchainWait(static_cast<float>(static_cast<double>(pGpu->lAcquireWaitNS) / SDL_NS_PER_MS));
    if (!bAcquired || !pSwapchain)
        return 0;
    pGpu->bPresented = true;
    if (!pComposed) {
        BlitPicture(pGpu, pSwapchain, lWidth, lHeight);
        return pSwapchain;
    }
    SDL_GPUBlitInfo Blit;
    SDL_zero(Blit);
    Blit.source.texture = pComposed;
    Blit.source.w = s_lOverlayWidth;
    Blit.source.h = s_lOverlayHeight;
    Blit.destination.texture = pSwapchain;
    Blit.destination.w = lWidth;
    Blit.destination.h = lHeight;
    Blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
    Blit.filter = SDL_GPU_FILTER_NEAREST;
    SDL_BlitGPUTexture(pGpu->pCommands, &Blit);
    return pSwapchain;
}

static bool CaptureDue(const SGpuSDL *pGpu)
{
    if (!pGpu->pszCaptureDirectory)
        return false;
    if (g_lCaptureBurst > 0)
        return true;
    if (!pGpu->lCaptureEvery || pGpu->lFrame % pGpu->lCaptureEvery != 0)
        return false;
    if (pGpu->lCaptureRing)
        return true;
    return pGpu->lCaptureCount < pGpu->lCaptureLimit;
}

static SDL_GPUTransferBuffer *Download(SGpuSDL *pGpu, SDL_GPUTexture *pTexture, uint32 lWidth, uint32 lHeight)
{
    uint32 lSize = lWidth * lHeight * BYTES_PER_PIXEL;
    SDL_GPUTransferBufferCreateInfo BufferInfo;
    SDL_zero(BufferInfo);
    BufferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    BufferInfo.size = lSize;
    SDL_GPUTransferBuffer *pReadback = SDL_CreateGPUTransferBuffer(pGpu->pDevice, &BufferInfo);
    if (!pReadback) {
        SDL_SubmitGPUCommandBuffer(pGpu->pCommands);
        return 0;
    }
    SDL_GPUTextureRegion Region;
    SDL_zero(Region);
    Region.texture = pTexture;
    Region.w = lWidth;
    Region.h = lHeight;
    Region.d = 1;
    SDL_GPUTextureTransferInfo Destination;
    SDL_zero(Destination);
    Destination.transfer_buffer = pReadback;
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pGpu->pCommands);
    SDL_DownloadFromGPUTexture(pCopy, &Region, &Destination);
    SDL_EndGPUCopyPass(pCopy);
    SDL_GPUFence *pFence = SDL_SubmitGPUCommandBufferAndAcquireFence(pGpu->pCommands);
    if (pFence) {
        SDL_WaitForGPUFences(pGpu->pDevice, true, &pFence, 1);
        SDL_ReleaseGPUFence(pGpu->pDevice, pFence);
    } else {
        SDL_WaitForGPUIdle(pGpu->pDevice);
    }
    return pReadback;
}

// SDL frees finished work when a frame asks for the swapchain. A hidden or
// minimised window never does, and playing on behind it filled the GPU's memory
// at 10 MB a frame, so wait for each of those frames instead.
static void SubmitUnpresented(SGpuSDL *pGpu)
{
    SDL_GPUFence *pFence = SDL_SubmitGPUCommandBufferAndAcquireFence(pGpu->pCommands);
    if (!pFence)
        return;
    const uint64 lStart = SDL_GetTicksNS();
    SDL_WaitForGPUFences(pGpu->pDevice, true, &pFence, 1);
    SDL_ReleaseGPUFence(pGpu->pDevice, pFence);
    pGpu->lAcquireWaitNS = SDL_GetTicksNS() - lStart;
    DebugStatsAddSwapchainWait(static_cast<float>(static_cast<double>(pGpu->lAcquireWaitNS) / SDL_NS_PER_MS));
}

static void Capture(SGpuSDL *pGpu, SDL_GPUTexture *pTexture, uint32 lWidth, uint32 lHeight, bool bSwapRedBlue, const char *pszPath = 0)
{
    SDL_GPUTransferBuffer *pReadback = Download(pGpu, pTexture, lWidth, lHeight);
    if (!pReadback)
        return;
    uint8 *pPixels = static_cast<uint8 *>(SDL_MapGPUTransferBuffer(pGpu->pDevice, pReadback, false));
    if (!pPixels) {
        SDL_ReleaseGPUTransferBuffer(pGpu->pDevice, pReadback);
        return;
    }
    const uint32 lPixels = lWidth * lHeight;
    for (uint32 i = 0; bSwapRedBlue && i != lPixels; i++) {
        uint8 *p = pPixels + static_cast<size_t>(i) * BYTES_PER_PIXEL;
        const uint8 t = p[0];
        p[0] = p[2];
        p[2] = t;
    }
    // A flashed frame (a one-frame white screen) is kept whatever the ring
    // position: count the near-white pixels and save those frames separately.
    uint32 lWhite = 0;
    for (uint32 i = 0; i != lPixels; i++) {
        const uint8 *p = pPixels + static_cast<size_t>(i) * BYTES_PER_PIXEL;
        if (p[0] > 240 && p[1] > 240 && p[2] > 240)
            lWhite++;
    }
    char szPath[1024];
    if (pszPath)
        SDL_strlcpy(szPath, pszPath, sizeof(szPath));
    else if (lWhite * 2 > lPixels)
        SDL_snprintf(szPath, sizeof(szPath), "%s/flash%05u.png", pGpu->pszCaptureDirectory, pGpu->lFrame);
    else if (pGpu->lCaptureRing)
        SDL_snprintf(szPath, sizeof(szPath), "%s/ring%05u.png", pGpu->pszCaptureDirectory,
            pGpu->lFrame % pGpu->lCaptureRing);
    else
        SDL_snprintf(szPath, sizeof(szPath), "%s/frame%05u.png", pGpu->pszCaptureDirectory, pGpu->lFrame);
    GpuWritePNG(szPath, pPixels, lWidth, lHeight);
    SDL_UnmapGPUTransferBuffer(pGpu->pDevice, pReadback);
    SDL_ReleaseGPUTransferBuffer(pGpu->pDevice, pReadback);
    if (!pszPath)
        pGpu->lCaptureCount++;
}

uint8 *GpuReadPicture(SGpuSDL *pGpu, uint32 *pWidth, uint32 *pHeight)
{
    if (!pGpu->pDevice || !pGpu->pColorTarget || pGpu->pCommands)
        return 0;
    pGpu->pCommands = SDL_AcquireGPUCommandBuffer(pGpu->pDevice);
    if (!pGpu->pCommands)
        return 0;
    const uint32 lWidth = s_View.lWidth;
    const uint32 lHeight = s_View.lHeight;
    EnhanceResolveFxaa(pGpu, false);
    SDL_GPUTransferBuffer *pReadback = Download(pGpu, pGpu->pColorTarget, lWidth, lHeight);
    pGpu->pCommands = 0;
    if (!pReadback)
        return 0;
    const size_t lSize = static_cast<size_t>(lWidth) * lHeight * BYTES_PER_PIXEL;
    const uint8 *pMapped = static_cast<const uint8 *>(SDL_MapGPUTransferBuffer(pGpu->pDevice, pReadback, false));
    uint8 *pPixels = pMapped ? static_cast<uint8 *>(SDL_malloc(lSize)) : 0;
    if (pPixels)
        SDL_memcpy(pPixels, pMapped, lSize);
    if (pMapped)
        SDL_UnmapGPUTransferBuffer(pGpu->pDevice, pReadback);
    SDL_ReleaseGPUTransferBuffer(pGpu->pDevice, pReadback);
    *pWidth = lWidth;
    *pHeight = lHeight;
    return pPixels;
}

bool GpuSavePicture(SGpuSDL *pGpu, const char *pszPath)
{
    uint32 lWidth = 0;
    uint32 lHeight = 0;
    uint8 *pPixels = GpuReadPicture(pGpu, &lWidth, &lHeight);
    const bool bSaved = pPixels && GpuWritePNG(pszPath, pPixels, lWidth, lHeight);
    SDL_free(pPixels);
    return bSaved;
}

void GpuSubmitScene(SGpuSDL *pGpu)
{
    if (!pGpu->pCommands)
        return;
    const uint64 lFinishStart = SDL_GetPerformanceCounter();
    GpuMovieUpload(pGpu);
    EnhanceFinishFrame(pGpu);
    g_DebugPresent.lFinish = SDL_GetPerformanceCounter() - lFinishStart;
    const uint64 lSubmitStart = SDL_GetPerformanceCounter();
    SDL_SubmitGPUCommandBuffer(pGpu->pCommands);
    g_DebugPresent.lSceneSubmit = SDL_GetPerformanceCounter() - lSubmitStart;
    pGpu->pCommands = 0;
    pGpu->bSceneSubmitted = true;
}

SGpuPresentSDL GpuComposeFrame(SGpuSDL *pGpu)
{
    SDL_assert(SDL_IsMainThread());
    pGpu->bPresented = false;
    pGpu->lAcquireWaitNS = 0;
    if (pGpu->pCommands)
        GpuSubmitScene(pGpu);
    if (!pGpu->bSceneSubmitted)
        return {};
    pGpu->bSceneSubmitted = false;
    pGpu->pCommands = SDL_AcquireGPUCommandBuffer(pGpu->pDevice);
    if (!pGpu->pCommands)
        return {};
    // A window picture takes the place of that frame's OPENBLOOD_CAPTURE_DIR
    // capture, if one is due as well.
    const bool bWindowPicture = s_szWindowPicture[0] != 0;
    const bool bCapture = bWindowPicture || CaptureDue(pGpu);
    if (bCapture)
        EnhanceResolveFxaa(pGpu, false);
    SDL_GPUTexture *pComposed = bCapture ? OverlayCaptureTarget(pGpu, bWindowPicture) : 0;
    if (pComposed) {
        BlitPicture(pGpu, pComposed, s_lOverlayWidth, s_lOverlayHeight);
        DebugUiRender(pGpu->pCommands, pComposed);
        LauncherSettingsRender(pGpu->pCommands, pComposed);
    }
    SDL_GPUTexture *pSwapchain = 0;
    if (pGpu->bSwapchain)
        pSwapchain = Composite(pGpu, pComposed);
    if (!pComposed) {
        DebugUiRender(pGpu->pCommands, pSwapchain);
        LauncherSettingsRender(pGpu->pCommands, pSwapchain);
    }
    return { bCapture, pComposed };
}

void GpuEndFrame(SGpuSDL *pGpu, SGpuPresentSDL present)
{
    if (!pGpu->pCommands)
        return;
    const char *pszWindowPicture = s_szWindowPicture[0] ? s_szWindowPicture : 0;
    if (present.overlay) {
        const bool bBgra = pGpu->SwapchainFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || pGpu->SwapchainFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
        Capture(pGpu, present.overlay, s_lOverlayWidth, s_lOverlayHeight, bBgra, pszWindowPicture);
    } else if (present.capture)
        Capture(pGpu, pGpu->pColorTarget, s_View.lWidth, s_View.lHeight, false, pszWindowPicture);
    else {
        const uint64 lSubmitStart = SDL_GetPerformanceCounter();
        if (pGpu->bPresented)
            SDL_SubmitGPUCommandBuffer(pGpu->pCommands);
        else
            SubmitUnpresented(pGpu);
        g_DebugPresent.lSubmit = SDL_GetPerformanceCounter() - lSubmitStart;
    }
    if (pszWindowPicture && present.capture) {
        s_szWindowPicture[0] = 0;
        s_lWindowPictureDone++;
    }
    if (g_lCaptureBurst > 0)
        g_lCaptureBurst--;
    pGpu->pCommands = 0;
    pGpu->lFrame++;
}

static void PutBigEndian(uint8 *pOut, uint32 lValue)
{
    pOut[0] = static_cast<uint8>(lValue >> 24);
    pOut[1] = static_cast<uint8>(lValue >> 16);
    pOut[2] = static_cast<uint8>(lValue >> 8);
    pOut[3] = static_cast<uint8>(lValue);
}

static bool WriteChunk(SDL_IOStream *pStream, const char *pszType, const uint8 *pData, uint32 lSize)
{
    uint8 Header[8];
    PutBigEndian(Header, lSize);
    SDL_memcpy(Header + 4, pszType, 4);
    uLong lCrc = crc32(0, Header + 4, 4);
    if (lSize)
        lCrc = crc32(lCrc, pData, lSize);
    uint8 Footer[4];
    PutBigEndian(Footer, static_cast<uint32>(lCrc));
    return SDL_WriteIO(pStream, Header, 8) == 8 && SDL_WriteIO(pStream, pData, lSize) == lSize && SDL_WriteIO(pStream, Footer, 4) == 4;
}

bool GpuWritePNG(const char *pszPath, const uint8 *pPixels, uint32 lWidth, uint32 lHeight, bool bKeepAlpha)
{
    uint32 lRowSize = lWidth * BYTES_PER_PIXEL + 1;
    uint32 lRawSize = lRowSize * lHeight;
    uint8 *pRaw = static_cast<uint8 *>(SDL_malloc(lRawSize));
    if (!pRaw)
        return false;
    for (uint32 y = 0; y != lHeight; y++) {
        uint8 *pRow = pRaw + y * lRowSize;
        pRow[0] = 0;
        SDL_memcpy(pRow + 1, pPixels + y * lWidth * BYTES_PER_PIXEL, lWidth * BYTES_PER_PIXEL);
        if (!bKeepAlpha) {
            for (uint32 x = 0; x != lWidth; x++)
                pRow[1 + x * BYTES_PER_PIXEL + 3] = 0xff;
        }
    }
    uLongf lPackedSize = compressBound(lRawSize);
    uint8 *pPacked = static_cast<uint8 *>(SDL_malloc(lPackedSize));
    if (!pPacked || compress2(pPacked, &lPackedSize, pRaw, lRawSize, 6) != Z_OK) {
        SDL_free(pPacked);
        SDL_free(pRaw);
        return false;
    }
    uint8 Header[13];
    PutBigEndian(Header, lWidth);
    PutBigEndian(Header + 4, lHeight);
    Header[8] = 8;
    Header[9] = 6;
    Header[10] = 0;
    Header[11] = 0;
    Header[12] = 0;
    static const uint8 Signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    SDL_IOStream *pStream = SDL_IOFromFile(pszPath, "wb");
    bool bWritten = pStream && SDL_WriteIO(pStream, Signature, 8) == 8 && WriteChunk(pStream, "IHDR", Header, sizeof(Header)) &&
        WriteChunk(pStream, "IDAT", pPacked, static_cast<uint32>(lPackedSize)) && WriteChunk(pStream, "IEND", 0, 0);
    if (pStream)
        SDL_CloseIO(pStream);
    SDL_free(pPacked);
    SDL_free(pRaw);
    return bWritten;
}
