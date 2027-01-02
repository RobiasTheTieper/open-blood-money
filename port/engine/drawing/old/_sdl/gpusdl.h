#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_GPUSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_GPUSDL_H

#include "openblood/engine_types.h"
#include <SDL3/SDL.h>

// The game draws in the PS2's 512 x 448 picture: every screen-space value the
// engine and the draw code produce is in these logical pixels. The render
// targets are that picture times the render scale and, in widescreen, wider:
// they cover fWidth logical pixels starting at fLeft, centred on the original
// 512, so the 3D view extends past the 4:3 edges and 2D stays in the middle.
enum {
    GPU_TARGET_WIDTH = 512,
    GPU_TARGET_HEIGHT = 448
};

struct SGpuViewSDL {
    float fLeft;
    float fWidth;
    float fScaleX;
    float fScaleY;
    uint32 lWidth;
    uint32 lHeight;
    float fDisplayAspect;
    bool bWide;
};

const SGpuViewSDL &GpuView();
// The narrowest picture shape to use (0: the window's). A narrower window
// shows the picture letterboxed; GpuFollowWindow applies a change.
void GpuSetMinimumAspect(float fAspect);
SDL_Window *GpuWindow();
// Centred fraction of the game picture available to menus and HUD elements.
SDL_FPoint GpuSafeUiScale();
// The desktop's share of the full size (UI scale's percentage).
float GpuDesktopUiScale();
// Desktop draws the HUD, menus and credits at the PC version's pixel size: the
// UI scale is Original PC, or Auto with the PC version's data.
bool GpuOriginalUiScale();
// Replaces a UI scale saved by v0.1.20 or earlier (UiScaleFromPixels), once
// there is a window.
void GpuUpdateUiScale();
// The area the HUD is placed in: its left edge and width in logical screen
// pixels (the 4:3 picture, or the whole widescreen picture with the HUD at the
// screen edges). Desktop uses 720 logical lines over GpuDesktopUiScale, or window
// pixels with GpuOriginalUiScale; phones and tablets follow the display density.
// False without a window size.
bool GpuHudArea(float *pfLeft, float *pfWidth, float *pfPixelsW, float *pfPixelsH);
// The render target's pixels per pixel of the window: the render scale, whatever
// the HUD's. What the PC sizes in its own pixels (the blurs, the grain) is
// drawn this many times larger.
float GpuPixelsPerWindowPixel();
// Logical screen pixels, offset by (fOriginX, fOriginY), to clip space over the
// whole target.
void GpuScreenToClip(float *pScreenToClip, float fOriginX, float fOriginY);
// In widescreen, a left edge at or before the picture's left border moves to
// the target's left edge, and a right edge at or past 512 to its right edge, so
// full-screen fills, clears and scissors cover the wider picture.
void GpuWidenScreenEdges(float *pfLeft, float *pfRight);
// A logical scissor (left, top, right, bottom) in target pixels, widened the
// same way when bWiden is set, and clamped to the target.
void GpuScissorRect(int32 lLeft, int32 lTop, int32 lRight, int32 lBottom, bool bWiden, SDL_Rect *pRect);
// A position in a window (SDL window coordinates) to logical screen pixels (512
// x 448, beyond 0 and 512 in widescreen). False outside the picture.
bool GpuWindowToLogical(SDL_Window *pWindow, float fWindowX, float fWindowY, float *pfX, float *pfY);
// The reverse: logical screen pixels to a position in the window (the PC
// version's centred mouse in the pause map). False without a picture.
bool GpuLogicalToWindow(SDL_Window *pWindow, float fX, float fY, float *pfWindowX, float *pfWindowY);
// Where the colour target is shown in a window of this many pixels: x, y,
// width and height in pixels (the bars excluded).
void GpuPictureRect(float fPixelsW, float fPixelsH, float *pRect);

struct SGpuSDL {
    SDL_Window *pWindow;
    SDL_GPUDevice *pDevice;
    SDL_GPUTexture *pColorTarget;
    SDL_GPUTexture *pTempTarget;
    SDL_GPUTexture *pCopyTarget;
    // The frame with a water mirror group's reflected view drawn into it
    // (PC-data water, zoldviewwatersdl.cpp); created on first use.
    SDL_GPUTexture *pReflectTarget;
    // The depth of the full-view water reflection drawn into pReflectTarget;
    // created on first use.
    SDL_GPUTexture *pReflectDepthTarget;
    SDL_GPUTexture *pDepthTarget;
    SDL_GPUTexture *pMsaaColor;
    SDL_GPUTexture *pMsaaDepth;
    SDL_GPUSampleCount Samples;
    SDL_GPUTextureFormat ColorFormat;
    SDL_GPUTextureFormat DepthFormat;
    SDL_GPUTextureFormat SwapchainFormat;
    bool bDepthSampler;
    bool bStencil;
    SDL_GPUCommandBuffer *pCommands;
    // GpuSubmitScene has submitted this frame's picture; GpuEndFrame presents it.
    bool bSceneSubmitted;
    bool bSwapchain;
    // The last frame got a drawable and was presented (a hidden or minimised
    // window's frames are not), and how long it waited for that drawable.
    bool bPresented;
    uint64 lAcquireWaitNS;
    uint32 lFrame;
    uint32 lCaptureEvery;
    uint32 lCaptureCount;
    uint32 lCaptureLimit;
    uint32 lCaptureRing;
    const char *pszCaptureDirectory;
};

// The device every window here is claimed for: Vulkan (SPIR-V shaders),
// Direct3D 12 (DXIL) or Metal (MSL), whichever SDL finds first.
SDL_GPUDevice *GpuCreateDevice();

// No GPU device could be had (pszWhat says what failed). With a display there
// is nothing to show the game on: the player is told why (no Vulkan driver,
// or Metal on Apple devices) and true is returned, for the caller to quit.
// Under the offscreen or dummy video driver (the headless test runs) it only
// logs, and the game goes on without drawing.
bool GpuReportUnavailable(const char *pszWhat);
SDL_Window *GpuCreateWindow();
bool GpuCanDisableVSync(SDL_GPUDevice *pDevice, SDL_Window *pWindow);
// The swapchain waits for the display's refresh: the vertical sync setting
// (on by default on phones and tablets), except in deterministic runs.
bool GpuVSyncWanted();
// The display paces the frames, so the frame limiter need not: vertical sync
// is on, the last frame was presented, and the frame rate is at least the
// window's display's refresh rate. A timer at the refresh rate drifts against
// the refresh and, when the two line up, shows some frames twice and drops
// others.
bool GpuSwapchainPaces(const SGpuSDL *pGpu, uint32 lFrameRate);
// Hands the launcher's window, already claimed for pDevice, to the next
// GpuOpen, so the game keeps it.
void GpuAdoptWindow(SDL_GPUDevice *pDevice, SDL_Window *pWindow);
// Window mode, size or display mode, and present mode from Settings().
void GpuApplyDisplaySettings(SDL_GPUDevice *pDevice, SDL_Window *pWindow);
// The present mode alone, from the vertical sync setting.
void GpuApplyPresentMode(SDL_GPUDevice *pDevice, SDL_Window *pWindow);
bool GpuOpen(SGpuSDL *pGpu);
bool GpuFollowWindow(SGpuSDL *pGpu);
// pReflectTarget, created the first time it is asked for.
SDL_GPUTexture *GpuReflectTarget(SGpuSDL *pGpu);
// pReflectDepthTarget, created the first time it is asked for.
SDL_GPUTexture *GpuReflectDepthTarget(SGpuSDL *pGpu);
void GpuClose(SGpuSDL *pGpu);
// A frame is drawn in two command buffers. GpuBeginFrame's holds the picture:
// the uploads, the passes and the draws, submitted by GpuSubmitScene. Then
// GpuComposeFrame acquires the drawable and records the overlay before
// the limiter waits. Only submission remains at the presentation deadline.
struct SGpuPresentSDL {
    bool capture;
    SDL_GPUTexture *overlay;
};
SDL_GPUCommandBuffer *GpuBeginFrame(SGpuSDL *pGpu);
void GpuSubmitScene(SGpuSDL *pGpu);
SGpuPresentSDL GpuComposeFrame(SGpuSDL *pGpu);
void GpuEndFrame(SGpuSDL *pGpu, SGpuPresentSDL present);
bool GpuWritePNG(const char *pszPath, const uint8 *pPixels, uint32 lWidth, uint32 lHeight, bool bKeepAlpha = false);
uint8 *GpuReadPicture(SGpuSDL *pGpu, uint32 *pWidth, uint32 *pHeight);
bool GpuSavePicture(SGpuSDL *pGpu, const char *pszPath);
// The window as presented, ImGui overlays included, saved to pszPath when the
// next frame is composed. Returns GpuWindowPicturesDone() as it was, which
// goes up once that picture is written.
uint32 GpuRequestWindowPicture(const char *pszPath);
uint32 GpuWindowPicturesDone();

// The optional Vulkan features the device was made with (GpuCreateDevice).
// Many phones lack some of them: most Mali and many PowerVR GPUs have no
// clip distances, and some lack depth clamping or anisotropic filtering.
// Without clip distances the programs that write one are made from their
// NO_CLIP_DISTANCE SPIR-V and reflected views clip with an oblique near plane
// (DrawListAddUniforms). Without depth clamping every pipeline clips depth,
// and without anisotropy every sampler filters without it: SDL makes them
// so (port/patches/sdl3/0002-gpu-optional-features-off.patch). All true on
// Direct3D 12, Metal and WebGPU.
struct SGpuFeaturesSDL {
    bool bClipDistance;
    bool bDepthClamp;
    bool bAnisotropy;
};
const SGpuFeaturesSDL &GpuFeatures();

// SDL_CreateGPUGraphicsPipeline, timed as first-use work for the perf log
// (DebugStatsAddFirstUse): a driver compiles the pipeline here, which takes
// long on a phone.
SDL_GPUGraphicsPipeline *GpuCreateGraphicsPipeline(SDL_GPUDevice *pDevice, const SDL_GPUGraphicsPipelineCreateInfo *pInfo);

// Pipeline and texture setup the renderer's passes share.
// A vertex attribute: its location, format and byte offset in the vertex.
void GpuVertexAttribute(SDL_GPUVertexAttribute *pAttribute, uint32 lLocation, SDL_GPUVertexElementFormat Format, uint32 lOffset);
// pInfo's vertex input: one per-vertex buffer of lPitch bytes, described in
// pBuffer, read by the lNrAttributes attributes of pAttributes. pBuffer and
// pAttributes must last until the pipeline is created.
void GpuSetVertexInput(SDL_GPUGraphicsPipelineCreateInfo *pInfo, SDL_GPUVertexBufferDescription *pBuffer, uint32 lPitch,
    const SDL_GPUVertexAttribute *pAttributes, uint32 lNrAttributes);
// A sampler's create info: linear filtering (else nearest), the nearest mip
// level, and every address mode Mode.
void GpuSamplerInfo(SDL_GPUSamplerCreateInfo *pInfo, bool bLinear, SDL_GPUSamplerAddressMode Mode);
// An RGBA8 2D texture to sample, of lLevels levels.
SDL_GPUTexture *GpuCreateTexture2D(SDL_GPUDevice *pDevice, uint32 lWidth, uint32 lHeight, uint32 lLevels);
// The same in another format (the BC and ASTC textures, texturesdl.cpp).
SDL_GPUTexture *GpuCreateTexture2DFormat(SDL_GPUDevice *pDevice, uint32 lWidth, uint32 lHeight, uint32 lLevels, SDL_GPUTextureFormat Format);
// An upload transfer buffer holding a copy of lSize bytes of pData, or 0
// (SDL_GetError says why).
SDL_GPUTransferBuffer *GpuCreateUploadBuffer(SDL_GPUDevice *pDevice, const void *pData, uint32 lSize);
// Copies lWidth x lHeight texels, packed at lOffset in pTransfer, into level
// lLevel of pTexture's layer (cube face) lLayer. A block-compressed level gives
// its rows and row length rounded up to whole blocks (lRowTexels, lRows), as
// Vulkan requires for the 2 x 2 and 1 x 1 levels; 0 for the level's own.
void GpuUploadTextureLevel(SDL_GPUCopyPass *pCopy, SDL_GPUTransferBuffer *pTransfer, uint32 lOffset, SDL_GPUTexture *pTexture, uint32 lLevel,
    uint32 lLayer, uint32 lWidth, uint32 lHeight, uint32 lRowTexels = 0, uint32 lRows = 0);

// Frames left to capture whatever OPENBLOOD_CAPTURE_EVERY says (with
// OPENBLOOD_CAPTURE_DIR set). The scripted tests raise it around the frames
// they want kept; GpuEndFrame counts it down.
extern int32 g_lCaptureBurst;

// Movie playback presents its decoded frame over the scene. The video player
// stages one RGBA frame per game frame; the next GpuEndFrame uploads it and
// composites it instead of the scene target. GpuMovieStop returns the scene.
struct SMovieBorders;
void GpuMovieFrame(const void *pPixels, uint32 lWidth, uint32 lHeight, SMovieBorders borders);
void GpuMovieStop();
bool GpuMovieActive();

#endif
