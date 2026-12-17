// The PC version's HUD size (pc_hud_size; pchudsdl.h).
#include "hitman3/gui/_sdl/pchudsdl.h"
#include "hitman3/gui/_sdl/hudanchorsdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/enginedata/gamedata.h"
#include "engine/system/_sdl/portoverride.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/sysinterface.h"
#include "engine/globals/globals.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>

static const ZCAMERA *s_pHudCamera;

// The HUD area: its left edge in logical pixels, its width in logical pixels and
// its size in window pixels.
static bool HudArea(float *pfLeft, float *pfWidth, float *pfPixelsW, float *pfPixelsH)
{
    if (!Settings().bPcHudSize)
        return false;
    if (!GpuHudArea(pfLeft, pfWidth, pfPixelsW, pfPixelsH) || *pfPixelsW <= 0.0f || *pfPixelsH <= 0.0f)
        return false;
    const SDL_FPoint safe = GpuSafeUiScale();
    const float width = safe.x < 1.0f ? SDL_min(*pfWidth, GpuView().fWidth * safe.x) : *pfWidth;
    *pfLeft += (*pfWidth - width) * 0.5f;
    *pfPixelsW *= width / *pfWidth;
    *pfWidth = width;
    *pfPixelsH *= safe.y;
    return true;
}

bool PortPcHudSize()
{
    float fLeft, fWidth, fPixelsW, fPixelsH;
    return HudArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH);
}

void PortPcHudResolution(float *pfWidth, float *pfHeight)
{
    float fLeft, fWidth;
    if (HudArea(&fLeft, &fWidth, pfWidth, pfHeight))
        return;
    *pfWidth = static_cast<float>(g_pSysInterface->m_lResolution[0]);
    *pfHeight = static_cast<float>(g_pSysInterface->m_lResolution[1]);
}

void PortPcHudFromLogical(float *pfX, float *pfY)
{
    float fLeft, fWidth, fPixelsW, fPixelsH;
    if (!HudArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH))
        return;
    *pfX = (*pfX - fLeft) * fPixelsW / fWidth;
    const float height = static_cast<float>(g_pSysInterface->m_lResolution[1]);
    const float safeHeight = height * GpuSafeUiScale().y;
    *pfY = (*pfY - (height - safeHeight) * 0.5f) * fPixelsH / safeHeight;
}

static float s_fPlacedWidth;
static float s_fPlacedHeight;

void PortPcHudPlaced(float fWidth, float fHeight)
{
    s_fPlacedWidth = fWidth;
    s_fPlacedHeight = fHeight;
}

bool PortPcHudPlacedFor(float fWidth, float fHeight, float *pfOldWidth, float *pfOldHeight)
{
    if (fWidth == s_fPlacedWidth && fHeight == s_fPlacedHeight)
        return false;
    *pfOldWidth = s_fPlacedWidth;
    *pfOldHeight = s_fPlacedHeight;
    s_fPlacedWidth = fWidth;
    s_fPlacedHeight = fHeight;
    return true;
}

void PortPcHudSetCamera(const ZCAMERA *pCamera)
{
    s_pHudCamera = pCamera;
}

bool PortPcHudCameraScale(const ZCAMERA *pCamera, float *pfLeft, float *pfTop, float *pfScaleX, float *pfScaleY)
{
    if (!pCamera || pCamera != s_pHudCamera)
        return false;
    const SDL_FPoint safe = GpuSafeUiScale();
    const float height = static_cast<float>(g_pSysInterface->m_lResolution[1]);
    float fWidth, fPixelsW, fPixelsH;
    if (!HudArea(pfLeft, &fWidth, &fPixelsW, &fPixelsH)) {
        // The original fixed-size HUD is scaled about the screen centre.
        if (safe.x == 1.0f && safe.y == 1.0f)
            return false;
        const float width = GPU_TARGET_WIDTH + 2.0f * PortHudEdgeShift();
        const float fit = SDL_min(safe.y, GpuView().fWidth * safe.x / width);
        if (fit >= 1.0f)
            return false;
        *pfLeft = GPU_TARGET_WIDTH * (1.0f - fit) * 0.5f;
        *pfTop = height * (1.0f - fit) * 0.5f;
        *pfScaleX = *pfScaleY = fit;
        return true;
    }
    *pfTop = height * (1.0f - safe.y) * 0.5f;
    *pfScaleX = fWidth / fPixelsW;
    *pfScaleY = height * safe.y / fPixelsH;
    return true;
}

OBM_PRIVATE_MEMBER(XmlGuiBackgroundCam, ZXMLGUISystem, ZCAMERA *, m_pBackgroundCam);
OBM_PRIVATE_MEMBER(XmlGuiMenuCam, ZXMLGUISystem, ZCAMERA *, m_pMenuCam);
OBM_PRIVATE_MEMBER(XmlGuiDialogCam, ZXMLGUISystem, ZCAMERA *, m_pDialogCam);
OBM_PRIVATE_MEMBER(XmlGuiTrcCam, ZXMLGUISystem, ZCAMERA *, m_pTRCCam);
OBM_PRIVATE_MEMBER(XmlGuiGot3dBackground, ZXMLGUISystem, bool, m_bGot3dBackground);

bool PortMenuShows3DItems(const char *pszName)
{
    if (!pszName || !*pszName)
        return false;
    return strcmp(pszName, "InventoryMenu") == 0 ||
        strcmp(pszName, "WeaponSelectMenu") == 0 ||
        strcmp(pszName, "WeaponDetailsMenu") == 0 ||
        strcmp(pszName, "CustomWeaponMenu") == 0 ||
        strcmp(pszName, "WeaponUpgradeMenu") == 0 ||
        strcmp(pszName, "ItemUpgradeMenu") == 0;
}

bool PortPcMenuCameraScale(const ZCAMERA *pCamera, float *pfScaleX, float *pfScaleY)
{
    const SDL_FPoint safe = GpuSafeUiScale();
    const bool inset = safe.x < 1.0f || safe.y < 1.0f;
    if (!pCamera || (!Settings().bPcHudSize && !inset) || !g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    if (!pMenus || pMenus->GetNumOfWindows() <= 0)
        return false;
    const bool bIsBackground = (pCamera == pMenus->*OBM_PRIVATE(XmlGuiBackgroundCam)) &&
        !(pMenus->*OBM_PRIVATE(XmlGuiGot3dBackground));
    if (!bIsBackground &&
        pCamera != pMenus->*OBM_PRIVATE(XmlGuiMenuCam) &&
        pCamera != pMenus->*OBM_PRIVATE(XmlGuiDialogCam) &&
        pCamera != pMenus->*OBM_PRIVATE(XmlGuiTrcCam))
        return false;
    IWindowInterface *pTop = pMenus->GetTopWindow();
    const bool items = pTop && PortMenuShows3DItems(pTop->GetName());
    if (items && !inset)
        return false;
    float fLeft, fWidth, fPixelsW, fPixelsH;
    float fScaleX = 1.0f, fScaleY = 1.0f;
    if (!items && Settings().bPcHudSize && GpuHudArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH) && fPixelsW > 0 && fPixelsH > 0) {
        fScaleX = SDL_min(fWidth / fPixelsW, 1.0f);
        fScaleY = SDL_min(static_cast<float>(g_pSysInterface->m_lResolution[1]) / fPixelsH, 1.0f);
    }
    // The XML cameras and their inverse touch hit test share this transform.
    if (inset) {
        const float fit = SDL_min(1.0f, SDL_min(safe.y / fScaleY, GpuView().fWidth * safe.x / (GPU_TARGET_WIDTH * fScaleX)));
        fScaleX *= fit;
        fScaleY *= fit;
    }
    if (fScaleX >= 0.999f && fScaleY >= 0.999f)
        return false;
    *pfScaleX = fScaleX;
    *pfScaleY = fScaleY;
    return true;
}

bool PortPcMenuScale(float *pfScaleX, float *pfScaleY)
{
    if (!g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    return pMenus && PortPcMenuCameraScale(pMenus->*OBM_PRIVATE(XmlGuiMenuCam), pfScaleX, pfScaleY);
}
