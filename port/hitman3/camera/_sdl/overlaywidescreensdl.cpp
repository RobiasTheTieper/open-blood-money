// The overlay camera's masks in widescreen (docs/guide/resolution-and-widescreen.md,
// "Scopes and binoculars").
//
// ZHM3OverlayCameraClass draws the active overlay group (the scope, binocular,
// keyhole or closet mask) 495 units in front of its own perspective camera.
// The masks are modelled for the 4:3 picture, so in widescreen, where the 3D
// view extends past the 4:3 edges, the sides showed the scene behind the mask:
// the binocular and keyhole views had the unmagnified game view at both edges.
// A scope that uses the centre camera (USECENTER, the W2000's and the air
// rifle's ring scopes) is a round ring over the normal view by design, so its
// sides stay as they are.
#include "hitman3/camera/_sdl/overlaywidescreensdl.h"
#include "hitman3/camera/hm3overlaycameraclass.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/zstdlib/ccom.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/system/_sdl/portoverride.h"
#include "engine/system/_sdl/disc.h"
#include "engine/enginedata/gamedata.h"
#include "engine/geomsbase/zcamera.h"
#include <SDL3/SDL_stdinc.h>

OBM_PRIVATE_MEMBER(OverlayCurrentType, ZHM3OverlayCameraClass, ZHM3OverlayCameraClass::EOverlayType, m_eCurrentOverLayType);
OBM_PRIVATE_MEMBER(OverlayActive, ZHM3OverlayCameraClass, ZGROUP *, m_pActiveOverlay);

bool PortIsOverlayCamera(const ZCAMERA *pCamera)
{
    return pCamera && IsGeomType<ZHM3OverlayCameraClass>(const_cast<ZCAMERA *>(pCamera));
}

// The priority CMainMenu::Init2 gives its overlay and logo cameras.
static const int32 MENU_SCENE_OVERLAY_PRIORITY = 1000;
// The mesh with the dark edges, in front of the scene's own camera.
static const char s_szMenuSceneEdges[] = "PostFilterOverlay_Init";

// The picture's width in 4:3 pictures of its height, 1 where nothing is enlarged.
static float MenuSceneWidth()
{
    if (!DiscIsXbox360() || !g_pGameData || !g_pGameData->IsFrontEnd())
        return 1.0f;
    return SDL_max(GpuView().fDisplayAspect / (4.0f / 3.0f), 1.0f);
}

// No further than at 16:9, the console's picture: past it the logo would leave the
// top.
static float MenuSceneZoom(float fWidth)
{
    return SDL_min(fWidth, 4.0f / 3.0f);
}

float PortMenuSceneZoom(const ZCAMERA *pCamera)
{
    if (!pCamera || !(pCamera->CameraCon & CAMERA_OVERLAY) || pCamera->CameraListPri != MENU_SCENE_OVERLAY_PRIORITY)
        return 1.0f;
    return MenuSceneZoom(MenuSceneWidth());
}

bool PortMenuSceneEdgesZoom(ZBaseGeom *pBaseGeom, float *pZoomX, float *pZoomY)
{
    const float fWidth = MenuSceneWidth();
    if (fWidth == 1.0f || !pBaseGeom || !pBaseGeom->Name() || SDL_strcmp(pBaseGeom->Name(), s_szMenuSceneEdges))
        return false;
    *pZoomX = fWidth;
    *pZoomY = MenuSceneZoom(fWidth);
    return true;
}

bool PortOverlayCoversPicture(ZCAMERA *pCamera)
{
    if (!GpuView().bWide || !pCamera || !IsGeomType<ZHM3OverlayCameraClass>(pCamera))
        return false;
    ZHM3OverlayCameraClass *pOverlay = static_cast<ZHM3OverlayCameraClass *>(pCamera);
    if (!(pOverlay->*OBM_PRIVATE(OverlayActive)))
        return false;
    switch (pOverlay->*OBM_PRIVATE(OverlayCurrentType)) {
    case ZHM3OverlayCameraClass::eBinoculars:
    case ZHM3OverlayCameraClass::eKeyhole:
    case ZHM3OverlayCameraClass::eCloset:
        return true;
    case ZHM3OverlayCameraClass::eSniper:
        return static_cast<int32>(CComRead(g_pEngineData->GetSceneCom(), "USECENTER")) == 0;
    default:
        return false;
    }
}
