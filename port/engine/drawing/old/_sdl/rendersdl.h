#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_RENDERSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_RENDERSDL_H

#include "engine/drawing/renderbase.h"
#include "engine/drawing/old/_sdl/drawlistsdl.h"

enum {
    RENDER_WIDTH = 512,
    RENDER_HEIGHT = 448,
    RENDER_MAX_FLIP_CALLBACKS = 8
};

struct SFlipCallBack {
    void (*m_pCallBack)(void *pData);
    void *m_pData;
};

class ZRenderSDL : public ZRender {
public:
    ZRenderSDL();
    virtual ~ZRenderSDL();
    virtual bool BeginScene();
    virtual bool EndScene();
    virtual void FadeScreen(float fTime, uint32 lColor);
    virtual void Flip();
    virtual void ToggleMode(int eMode);
    virtual float PixelAspectXY() const;
    virtual void DrawMouse(int iMouse);
    virtual void ProgressBar(float fPercent, uint32 dwColor1, uint32 dwColor2);

    void Init();
    void AddFlipCallBack(void (*pCallBack)(void *pData), void *pData);
    void UpdateFlipCallBacks();
    void WaitForNextFrame();

    // The picture's command buffer, then the present's (GpuSubmitScene).
    void RenderScene();
    void Present();
    void PresentOverlay(float fLeft, float fTop, float fRight, float fBottom, uint32 lColor, uint32 lAlpha);
    // The picture under the progress bar, in place of the last frame. The
    // renderer takes the texture and releases it at the next call.
    void SetBackdrop(SDL_GPUTexture *pTexture, float fAspect);

    SFlipCallBack m_FlipCallBacks[RENDER_MAX_FLIP_CALLBACKS];
    uint32 m_lNrFlipCallBacks;
    bool m_bInScene;
    bool m_bGpu;
    uint64 m_lNextFrameTime;
    SDL_GPUTexture *m_pBackdrop;
    float m_fBackdropAspect;
    SGpuSDL &m_Gpu;
    SDrawListSDL &m_DrawList;
};

SDL_GPUDevice *RenderDeviceSDL();
// The frame whose draw list is being recorded (SGpuSDL::lFrame).
uint32 RenderGpuFrameSDL();
uint32 RenderFrameRateSDL();
void RenderUpdateFlipCallBacksSDL();
void RenderShutdownSDL();
bool RenderSavePictureSDL(const char *pszPath);
uint8 *RenderReadPictureSDL(uint32 *pWidth, uint32 *pHeight);
// The window as presented, ImGui overlays included (touch controls, the
// launcher's settings), saved when the next frame is composed: false with no
// device. *plDone gets RenderWindowPicturesDoneSDL() as it was; that count goes
// up once the picture is written.
bool RenderRequestWindowPictureSDL(const char *pszPath, uint32 *plDone);
uint32 RenderWindowPicturesDoneSDL();

#endif
