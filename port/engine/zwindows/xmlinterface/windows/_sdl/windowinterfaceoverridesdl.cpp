// Port replacement of IWindowInterface::OpenWindow
// (src/engine/zwindows/xmlinterface/windows/windowinterface.cpp, 0x00225be0).
//
// A window's background picture is placed at the window's top left at its own
// size. The PC installation's front-end pictures (HitmanBackground,
// HitmanBackgroundFaded: 47 in front of the Las Vegas sign) are 1024 x 768,
// made for the PC's 1024 x 768 windows, where the PC shows the whole picture
// centred on the screen. In the PS2's 512 x 448 windows the port reads, the
// picture's top left quarter filled the window: 47's head and nothing else. A
// picture taller than its window is scaled to the window's height and centred
// on it, so the whole picture shows as on the PC; the disc's pictures, made
// for the window, are left as they are. With the PC's own windows
// (PortPcMenuOriginalLayout) the pictures still fill the screen, not only the
// 1024 x 768 pixels the PC gave them.
//
// Over a 3D scene the picture's camera keeps the units of the 512 x 448 screen
// whatever size the page has (PortMenuBackgroundIsScreen). The Xbox 360's pages
// have 360 lines, so a picture made for the screen, as behind a custom level's
// results (BuildDebriefing, front.cpp), is centred on the page at its own size.
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "engine/zwindows/xmlinterface/system/resourcemanager.h"
#include "engine/zwindows/xmlinterface/elements/colorset.h"
#include "engine/zwindows/interface.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zwindows/xmlinterface/readers/_sdl/pcmenublockssdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "hitman3/gui/_sdl/pchudsdl.h"

// Port: fits a background picture taller than its window to the window's
// height and centres it. Only a picture of one ZWINOBJ is changed (the
// front-end pictures are). Its bounds are scaled by the object's scale
// (ZWINOBJ::CalcCenSize), so its own size is the half size over that scale;
// the scale this sets is reset each time the window opens.
static void FitLargeBackground(ZWINGROUP *pWinGroup, const float *v2Pos, const float *v2WindowSize, bool bXenonPage)
{
    if (!pWinGroup || !pWinGroup->m_pBaseGeom)
        return;
    ZWINOBJ *pPicture = 0;
    const ZBaseGeom *pPictureGeom = 0;
    for (const ZBaseGeom *pBaseGeom = pWinGroup->m_pBaseGeom; pBaseGeom; pWinGroup->RecurGetNext(&pBaseGeom)) {
        ZWINOBJ *pWinObj = static_cast<ZWINOBJ *>(pBaseGeom->m_pExtraGeom);
        if (!IsGeomType<ZWINOBJ>(pWinObj))
            continue;
        if (pPicture)
            return;
        pPicture = pWinObj;
        pPictureGeom = pBaseGeom;
    }
    if (!pPicture || !(pPicture->m_v2Scale[0] > 0.0f) || !(pPicture->m_v2Scale[1] > 0.0f))
        return;
    const float fWidth = 2.0f * pPictureGeom->Size()[0] / pPicture->m_v2Scale[0];
    const float fHeight = 2.0f * pPictureGeom->Size()[1] / pPicture->m_v2Scale[1];
    if (!(fWidth > 0.0f && fHeight > v2WindowSize[1] + 1.0f))
        return;
    // A logical 512x448 screen is displayed as 4:3. Fit the complete
    // picture using square source pixels, including 16:9 Xbox artwork.
    const float pixelAspect = bXenonPage ? 1.0f : (4.0f / 3.0f) * GPU_TARGET_HEIGHT / GPU_TARGET_WIDTH;
    const float width = bXenonPage ? v2WindowSize[0] : v2WindowSize[0] * GpuView().fWidth / GPU_TARGET_WIDTH;
    float fScale = SDL_min(v2WindowSize[1] / fHeight, width * pixelAspect / fWidth);
    if (bXenonPage && PortMenuBackgroundIsScreen() && fHeight <= GPU_TARGET_HEIGHT + 1.0f)
        fScale = 1.0f;
    float v2Scale[2] = { fScale / pixelAspect, fScale };
    pPicture->SetScale(v2Scale, false);
    const float *pPicturePos = pPictureGeom->Pos();
    pWinGroup->SetPos(v2Pos[0] + (v2WindowSize[0] - fWidth * v2Scale[0]) * 0.5f - pPicturePos[0],
        v2Pos[1] + (v2WindowSize[1] - fHeight * fScale) * 0.5f - pPicturePos[1], 0.0f);
}

void IWindowInterface::OpenWindow(ZResourceManager *pResourceManager, bool bPushWindow, ZWINGROUP *pParent, bool bGrapFocus)
{
    m_bOpen = true;
    V2 v2Pos = { 0.0f, 0.0f };
    ZWINGROUP *pBackgroundParent = pParent;
    ZColorSet ColorSet;
    if (!m_sBackground.empty() && !IsDialog() && !IsTRC()) {
        V3 v3Pos;
        pParent->GetPos(v3Pos);
        v2copy(v2Pos, v3Pos);
        pBackgroundParent = pResourceManager->GetBackgroundWinGroup();
    }
    if (m_bBackgroundIsFrame) {
        m_pFrameBackground = pResourceManager->GetFrame(v2Pos, &ColorSet, pBackgroundParent, m_v2WindowSize,
            m_sBackground.c_str(), ZResourceManager::ELEFT);
    } else {
        m_pWinGroupBackGround = pResourceManager->GetGraphic(v2Pos, &ColorSet, pBackgroundParent, m_sBackground.c_str(),
            ZResourceManager::ELEFT, -1);
        // Port: a picture taller than the window is fitted to it and centred,
        // and in the PC's front-end windows to the screen in their middle.
        V2 v2Fit = { m_v2WindowSize[0], m_v2WindowSize[1] };
        if (PortPcMenuOriginalLayout() && v2Fit[0] > 640.0f) {
            v2Fit[0] = GPU_TARGET_WIDTH;
            v2Fit[1] = GPU_TARGET_HEIGHT;
        }
        V2 v2FitPos = { v2Pos[0] + (m_v2WindowSize[0] - v2Fit[0]) * 0.5f, v2Pos[1] + (m_v2WindowSize[1] - v2Fit[1]) * 0.5f };
        FitLargeBackground(m_pWinGroupBackGround, v2FitPos, v2Fit, PortMenuIsXenonPage(GetName()));
    }
}
