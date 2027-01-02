// The PC version's HUD size (pc_hud_size; pchudsdl.h).
#include "hitman3/gui/_sdl/pchudsdl.h"
#include "hitman3/gui/_sdl/hudanchorsdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/drawing/old/_sdl/zoldviewsdl.h"
#include "engine/enginedata/gamedata.h"
#include "engine/system/_sdl/portoverride.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/sysinterface.h"
#include "engine/globals/globals.h"
#include "engine/drawing/renderviewbase.h"
#include "engine/zwindows/xmlinterface/readers/_sdl/pcmenublockssdl.h"
#include "engine/zwindows/xmlinterface/system/menu3dcam.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "engine/zwindows/zpanel.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>

static const ZCAMERA *s_pHudCamera;

// The lines of the 448-line menu page a 16:9 picture shows with the menus at the
// HUD's size, the Xbox 360's: its 720, two to a menu unit.
static const float MENU_WIDE_HEIGHT = 360.0f;

bool PortAutoHudLayout()
{
    return !DISPLAY_FULLSCREEN_ONLY && Settings().bPcHudSize && !GpuOriginalUiScale();
}

bool PortPcPixelSize()
{
    return Settings().bPcHudSize && GpuOriginalUiScale();
}

// Fit the 640 x 360 interface, over the UI scale, inside the available picture. Keep the
// renderer's blur and credits independent of this HUD and menu transform.
static bool InterfaceArea(float *left, float *width, float *pixelsW, float *pixelsH)
{
    if (!GpuHudArea(left, width, pixelsW, pixelsH) || *pixelsW <= 0.0f || *pixelsH <= 0.0f)
        return false;
    if (PortAutoHudLayout()) {
        const float scale = SDL_max(640.0f / *pixelsW, 360.0f / *pixelsH) / GpuDesktopUiScale();
        *pixelsW *= scale;
        *pixelsH *= scale;
    }
    return true;
}

// The HUD area: its left edge in logical pixels, its width in logical pixels and
// its size in window pixels.
static bool HudArea(float *pfLeft, float *pfWidth, float *pfPixelsW, float *pfPixelsH)
{
    if (!Settings().bPcHudSize)
        return false;
    if (!InterfaceArea(pfLeft, pfWidth, pfPixelsW, pfPixelsH))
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
typedef IWindowInterface *XmlGuiWindowArray[32];
OBM_PRIVATE_MEMBER(XmlGuiWindowStack, ZXMLGUISystem, XmlGuiWindowArray, m_apWindowStack);

// The window a menu camera shows: the top window for the dialog and TRC
// cameras, the top window that is neither for the others. A page under a
// dialog kept the dialog's scale, so the weapon pages shrank behind it.
static IWindowInterface *CameraWindow(ZXMLGUISystem *pMenus, const ZCAMERA *pCamera)
{
    if (pCamera == pMenus->*OBM_PRIVATE(XmlGuiDialogCam) || pCamera == pMenus->*OBM_PRIVATE(XmlGuiTrcCam))
        return pMenus->GetTopWindow();
    const int32 lCount = SDL_min(pMenus->GetNumOfWindows(), 32);
    for (int32 i = lCount - 1; i >= 0; i--) {
        IWindowInterface *pWindow = (pMenus->*OBM_PRIVATE(XmlGuiWindowStack))[i];
        if (pWindow && !pWindow->IsDialog() && !pWindow->IsTRC())
            return pWindow;
    }
    return pMenus->GetTopWindow();
}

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

bool PortMenuIsBriefing(const char *name)
{
    static const char *const windows[] = {
        "MissionBriefing", "BriefingStandalone", "ObjectiveDetails", "ObjectiveDetailsStandalone",
        "HintDetails", "InfoList", "ReplayBriefingWindow"
    };
    if (!name)
        return false;
    for (const char *window : windows) {
        if (!strcmp(name, window))
            return true;
    }
    return false;
}

static bool NameIsIn(const char *name, const char *const *windows, size_t count)
{
    for (size_t i = 0; name && i != count; i++) {
        if (!strcmp(name, windows[i]))
            return true;
    }
    return false;
}

bool PortMenuIsXenonPage(const char *name)
{
    static const char *const premiss[] = {
        "WeaponSelectMenu", "WeaponDetailsMenu", "CustomWeaponMenu", "WeaponUpgradeMenu", "ItemUpgradeMenu",
        "ImprovedEquippedDialog", "NonConcealableDialog", "UpgradeDependencyDialog"
    };
    static const char *const postmiss[] = {
        "LevelPerformance", "LevelPerformance2", "MissionBreakdown", "ObjectivsDetail", "HighScores", "Bribes",
        "RestartConfirmation"
    };
    return (PortPcMenuXenonBriefing() && PortMenuIsBriefing(name)) ||
        (PortPcMenuXenonPremiss() && NameIsIn(name, premiss, SDL_arraysize(premiss))) ||
        (PortPcMenuXenonPostmiss() && NameIsIn(name, postmiss, SDL_arraysize(postmiss)));
}

// How much of the 448-line page a menu window fills, about its centre. The small
// windows (the pause menu, the training hints and the dialogs) know their size.
// The full-page ones here keep to the 360 lines the Xbox 360 shows
// (s_aXenonMainMenuEdits and s_aXenonSaveLoadEdits, pcmenublockssdl.cpp); any
// other may use the whole page.
static float MenuPageHeight(IWindowInterface *pWindow)
{
    static const char *const windows[] = {
        "LegalScreenMenu", "PressStartMenu", "ProfileMenu", "LoadSelectProfileMenu", "DeleteSelectProfileMenu",
        "EnterProfileNameMenu", "EnterProfileNamePadMenu", "MainMenu", "OptionMenu", "SoundMenu", "GraphicMenu",
        "ControlsMenu", "ButtonConfiguration", "DifficultySelectMenu", "SelectMissionMenu",
        "SaveOptionsMenu", "SaveCompleteMenu"
    };
    if (!pWindow)
        return GPU_TARGET_HEIGHT;
    const float height = pWindow->GetWindowSize()[1];
    if (height > 0.0f && height <= MENU_WIDE_HEIGHT)
        return height;
    const char *name = pWindow->GetName();
    for (const char *window : windows) {
        if (name && !strcmp(name, window))
            return MENU_WIDE_HEIGHT;
    }
    return GPU_TARGET_HEIGHT;
}

// The PC version's 640x480 page of the pre-mission weapon screens
// (PortPcMenuPremissLayout), centred on the 512x448 screen.
static const float PC_PAGE_WIDTH = 640.0f;
static const float PC_PAGE_HEIGHT = 480.0f;

static bool WindowIsPcPage(const char *pszName)
{
    return pszName && PortPcMenuPremissLayout() && PortMenuShows3DItems(pszName) && strcmp(pszName, "InventoryMenu") != 0;
}

// The page fills the 4:3 picture, inside the safe area, or takes the PC's pixel size.
static float PcPageFit()
{
    const SDL_FPoint safe = GpuSafeUiScale();
    float fit = SDL_min(1.0f, SDL_min(safe.y, GpuView().fWidth * safe.x / GPU_TARGET_WIDTH));
    float fLeft, fWidth, fPixelsW, fPixelsH;
    if (PortPcPixelSize() && InterfaceArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH))
        fit = SDL_min(fit, PC_PAGE_HEIGHT / fPixelsH);
    return fit;
}

static void PcPageScale(float *pfScaleX, float *pfScaleY)
{
    const float fit = PcPageFit();
    *pfScaleX = fit * GPU_TARGET_WIDTH / PC_PAGE_WIDTH;
    *pfScaleY = fit * GPU_TARGET_HEIGHT / PC_PAGE_HEIGHT;
}

void PortPcWeaponPageScissor(const uint32 *pViewport, int32 *pScissor)
{
    // At full size the page fills the 4:3 viewport. Scale both edges about
    // its centre, keeping the scissor's right and bottom edges inclusive.
    const float fit = PcPageFit();
    for (int i = 0; i != 2; i++) {
        const float centre = (pViewport[i] + pViewport[i + 2]) * 0.5f;
        pScissor[2 * i] = static_cast<int32>(SDL_floorf(centre + (pScissor[2 * i] - centre) * fit));
        pScissor[2 * i + 1] = static_cast<int32>(SDL_ceilf(centre + (pScissor[2 * i + 1] + 1 - centre) * fit)) - 1;
    }
}

// The Xbox 360's own page (PortMenuIsXenonPage), in menu units. It is square, unlike
// the 512x448 screen it is centred on.
static const float XENON_PAGE_WIDTH = 640.0f;
static const float XENON_PAGE_HEIGHT = 360.0f;

static bool WindowIsXenonPage(IWindowInterface *pWindow)
{
    return pWindow && PortMenuIsXenonPage(pWindow->GetName());
}

// The whole page, as large as the picture and the UI scale allow. On a touch screen
// only the artwork fills the outer margin: a briefing's Back is at y=321 of 360, 147
// from the middle with its height, and the other screens' at 327, 158 from it.
static void XenonPageScale(bool bBriefing, float *pfScaleX, float *pfScaleY)
{
    const float fSquare = (3.0f / 4.0f) * GPU_TARGET_WIDTH / GPU_TARGET_HEIGHT;
    const SDL_FPoint safe = GpuSafeUiScale();
    float fLines = XENON_PAGE_HEIGHT / safe.y;
    float fLeft, fWidth, fPixelsW, fPixelsH;
    if (TouchControlsActive())
        fLines = SDL_max(XENON_PAGE_HEIGHT, (bBriefing ? 147.0f : 158.0f) * 2.0f / safe.y);
    else if (Settings().bPcHudSize && InterfaceArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH))
        fLines = SDL_max(fLines, fPixelsH);
    *pfScaleY = SDL_min(GPU_TARGET_HEIGHT / fLines, GpuView().fWidth * safe.x / (XENON_PAGE_WIDTH * fSquare));
    *pfScaleX = *pfScaleY * fSquare;
}

// The PC version's own windows (PortPcMenuOriginalLayout) are larger than the
// 512 x 448 screen they are centred on, and the Xbox 360's pages are wider.
static bool PcWindowPage(IWindowInterface *pWindow, float *pfWidth, float *pfHeight)
{
    if (!pWindow)
        return false;
    const bool bXenon = WindowIsXenonPage(pWindow);
    const float *v2Size = pWindow->GetWindowSize();
    if (!(bXenon || PortPcMenuOriginalLayout()) || !(v2Size[0] > GPU_TARGET_WIDTH))
        return false;
    *pfWidth = v2Size[0];
    *pfHeight = bXenon ? v2Size[1] : SDL_max(v2Size[1], static_cast<float>(GPU_TARGET_HEIGHT));
    return true;
}

// The lines of the front end's 768 that its menus use, about the middle.
static const float PC_FRONT_END_HEIGHT = 540.0f;

bool PortPcMenuIsWeaponPage(const ZCAMERA *pCamera)
{
    if (!PortPcMenuPremissLayout() || !pCamera || !g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    if (!pMenus || pMenus->GetNumOfWindows() <= 0)
        return false;
    if (pCamera != pMenus->*OBM_PRIVATE(XmlGuiBackgroundCam) && pCamera != pMenus->*OBM_PRIVATE(XmlGuiMenuCam))
        return false;
    IWindowInterface *pWindow = CameraWindow(pMenus, pCamera);
    return pWindow && WindowIsPcPage(pWindow->GetName());
}

// Port copy of ZMenu3DCam::SetViewPort (src/engine/zwindows/xmlinterface/system/menu3dcam.cpp, 0x002236c0).
void ZMenu3DCam::SetViewPort(float *v2Position, float *v2Size)
{
    ZOldViewSDL *pView = static_cast<ZOldViewSDL *>(m_pIView);
    pView->m_MenuViewport = { v2Position[0], v2Position[1], v2Position[0] + v2Size[0], v2Position[1] + v2Size[1] };
    pView->UpdateMenuViewport();
}

bool SMenuViewportSDL::Scaled(uint32 *pViewport) const
{
    if (fRight <= fLeft || fBottom <= fTop)
        return false;
    float fScaleX = 1.0f, fScaleY = 1.0f;
    if (PortPcMenuXenonPremiss())
        XenonPageScale(false, &fScaleX, &fScaleY);
    else if (PortPcMenuPremissLayout())
        PcPageScale(&fScaleX, &fScaleY);
    const float fCx = GPU_TARGET_WIDTH * 0.5f;
    const float fCy = GPU_TARGET_HEIGHT * 0.5f;
    pViewport[0] = static_cast<int>(fCx + (fLeft - fCx) * fScaleX);
    pViewport[1] = static_cast<int>(fCy + (fTop - fCy) * fScaleY);
    pViewport[2] = static_cast<int>(fCx + (fRight - fCx) * fScaleX);
    pViewport[3] = static_cast<int>(fCy + (fBottom - fCy) * fScaleY);
    return true;
}

void ZOldViewSDL::UpdateMenuViewport()
{
    uint32 aViewport[4];
    if (m_MenuViewport.Scaled(aViewport) && SDL_memcmp(aViewport, Viewport(), sizeof(aViewport)))
        SetViewport(aViewport);
}

bool PortMenuBackgroundIsScreen()
{
    const ZXMLGUISystem *pMenus = g_pGameData && g_pGameData->GetMenuElements() ? g_pGameData->GetMenuElements()->GetXMLGUISystem() : 0;
    return pMenus && pMenus->*OBM_PRIVATE(XmlGuiGot3dBackground);
}

bool PortPcMenuCameraScale(const ZCAMERA *pCamera, float *pfScaleX, float *pfScaleY)
{
    if (PortPcMenuIsWeaponPage(pCamera)) {
        PcPageScale(pfScaleX, pfScaleY);
        return true;
    }
    const SDL_FPoint safe = GpuSafeUiScale();
    const bool inset = safe.x < 1.0f || safe.y < 1.0f;
    if (!pCamera || !g_pGameData || !g_pGameData->GetMenuElements())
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
    IWindowInterface *pTop = CameraWindow(pMenus, pCamera);
    const char *name = pTop ? pTop->GetName() : 0;
    const float safeWidth = GpuView().fWidth * safe.x / GPU_TARGET_WIDTH;
    if (WindowIsXenonPage(pTop)) {
        XenonPageScale(PortMenuIsBriefing(name), pfScaleX, pfScaleY);
        return true;
    }
    // Without its own layout (pc_hud_size off) the Xbox 360's briefing artwork is
    // 16:9 behind the PS2's page, as on touch screens. Fit the 512x448 template
    // into that aspect, including the background and tap transform.
    if (PortMenuIsBriefing(name) && GpuView().bWide && (DiscIsXbox360() || TouchControlsActive())) {
        // Only the artwork fills the outer margin. Back is at y=401 of 448.
        const float wide = (16.0f / 9.0f) / (4.0f / 3.0f);
        *pfScaleY = SDL_min(1.0f, SDL_min(safe.y / 0.875f, safeWidth / wide));
        *pfScaleX = *pfScaleY * wide;
        return true;
    }
    // This centred panel occupies only 400x300 of the template. Use the
    // spare height for larger type and touch targets on phones.
    const bool phone = TouchControlsActive() && !TouchControlsTablet() && Settings().lUiScale == UI_SCALE_AUTO;
    if (phone && name && !strcmp(name, "IngameMenu")) {
        *pfScaleY = safe.y * 1.25f;
        *pfScaleX = SDL_min(safeWidth, *pfScaleY);
        return true;
    }
    const bool items = pTop && PortMenuShows3DItems(pTop->GetName());
    if (items && !inset)
        return false;
    float fLeft, fWidth, fPixelsW, fPixelsH;
    float fScaleX = 1.0f, fScaleY = 1.0f;
    float fMaxScale = 1.0f;
    float fPageWidth = GPU_TARGET_WIDTH;
    if (!items && !phone && Settings().bPcHudSize && InterfaceArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH)) {
        // A menu unit is a HUD unit, so a wide picture shows 360 of the page's
        // 448 lines. A window that needs more of them is fitted to the height.
        // Both axes shrink together so a square font texel stays square. The
        // PS2's fonts are made for its whole page.
        if (PcDataActive() && Settings().lVersion == GAME_VERSION_PC)
            fMaxScale = GPU_TARGET_HEIGHT / MenuPageHeight(pTop);
        fScaleX = fWidth / fPixelsW;
        fScaleY = static_cast<float>(g_pSysInterface->m_lResolution[1]) / fPixelsH;
        float fit = SDL_max(1.0f, SDL_max(fScaleX, fScaleY) / fMaxScale);
        float fPageHeight;
        if (PcWindowPage(pTop, &fPageWidth, &fPageHeight)) {
            // The PC's window is shown whole, whatever the UI scale is now.
            if (fPageHeight > PC_PAGE_HEIGHT * 1.5f)
                fPageHeight = PC_FRONT_END_HEIGHT;
            fMaxScale = GPU_TARGET_HEIGHT / fPageHeight;
            fit = SDL_max(1.0f, SDL_max(fScaleX * fPageWidth / GpuView().fWidth, fScaleY / fMaxScale));
        }
        fScaleX /= fit;
        fScaleY /= fit;
    }
    // The XML cameras and their inverse touch hit test share this transform.
    if (inset) {
        const float fit = SDL_min(1.0f,
            SDL_min(fMaxScale * safe.y / fScaleY, GpuView().fWidth * safe.x / (fPageWidth * fScaleX)));
        fScaleX *= fit;
        fScaleY *= fit;
    }
    if (SDL_fabsf(fScaleX - 1.0f) < 0.001f && SDL_fabsf(fScaleY - 1.0f) < 0.001f)
        return false;
    *pfScaleX = fScaleX;
    *pfScaleY = fScaleY;
    return true;
}

void PortPcInventoryLines(float *pfLines)
{
    float fLeft, fWidth, fPixelsW, fPixelsH;
    if (PortPcPixelSize() && InterfaceArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH))
        *pfLines = fPixelsH;
}

bool PortPcInventoryCameraTransform(const ZCAMERA *pCamera, float *pfScaleX, float *pfScaleY, float *pfOffsetY)
{
    if (!pCamera || !PortPcPixelSize() || !g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    if (!pMenus || pMenus->GetNumOfWindows() <= 0)
        return false;
    if (pCamera != pMenus->*OBM_PRIVATE(XmlGuiMenuCam) &&
        (pCamera != pMenus->*OBM_PRIVATE(XmlGuiBackgroundCam) || pMenus->*OBM_PRIVATE(XmlGuiGot3dBackground)))
        return false;
    IWindowInterface *pWindow = CameraWindow(pMenus, pCamera);
    if (!pWindow || !pWindow->GetName() || strcmp(pWindow->GetName(), "InventoryMenu") != 0)
        return false;
    float fLeft, fWidth, fPixelsW, fPixelsH;
    if (!InterfaceArea(&fLeft, &fWidth, &fPixelsW, &fPixelsH))
        return false;
    const float fHeight = static_cast<float>(g_pSysInterface->m_lResolution[1]);
    const float fSafeY = GpuSafeUiScale().y;
    *pfScaleX = fWidth / fPixelsW;
    *pfScaleY = fHeight / fPixelsH;
    const float fFit = SDL_min(1.0f, SDL_min(1.0f / *pfScaleX, fSafeY / *pfScaleY));
    *pfScaleX *= fFit;
    *pfScaleY *= fFit;
    *pfOffsetY = fHeight * 0.5f * (fSafeY - *pfScaleY);
    return true;
}

typedef ZXMLGUISystem::SMenuLayer XmlGuiMenuLayerArray[ZXMLGUISystem::NUM_OF_LAYERS];
OBM_PRIVATE_MEMBER(XmlGuiMenuLayers, ZXMLGUISystem, XmlGuiMenuLayerArray, m_aMenuLayer);

bool PortMenuOverlayCover(const ZCAMERA *pCamera)
{
    if (!pCamera || !g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    if (!pMenus)
        return false;
    int32 lLayer;
    if (pCamera == pMenus->*OBM_PRIVATE(XmlGuiMenuCam))
        lLayer = ZXMLGUISystem::EMENU;
    else if (pCamera == pMenus->*OBM_PRIVATE(XmlGuiDialogCam))
        lLayer = ZXMLGUISystem::EDIALOG;
    else if (pCamera == pMenus->*OBM_PRIVATE(XmlGuiTrcCam))
        lLayer = ZXMLGUISystem::ETRC;
    else
        return false;
    ZXMLGUISystem::SMenuLayer &Layer = (pMenus->*OBM_PRIVATE(XmlGuiMenuLayers))[lLayer];
    if (!Layer.pOverlayFrame || !Layer.pParent)
        return false;
    // The visible picture in the camera's logical units: the full width of a
    // wide window, and the menu scale undone around the screen's centre.
    float fScaleX = 1.0f, fScaleY = 1.0f, fOffsetY = 0.0f;
    if ((!PortPcInventoryCameraTransform(pCamera, &fScaleX, &fScaleY, &fOffsetY) && !PortPcMenuCameraScale(pCamera, &fScaleX, &fScaleY)) ||
        !(fScaleX > 0.0f) || !(fScaleY > 0.0f))
        fScaleX = fScaleY = 1.0f;
    const float fResX = static_cast<float>(g_pSysInterface->m_lResolution[0]);
    const float fResY = static_cast<float>(g_pSysInterface->m_lResolution[1]);
    const float fLeft = GpuView().fLeft;
    const float fRight = GpuView().fLeft + GpuView().fWidth;
    const float fMargin = 8.0f;
    const float x0 = fResX * 0.5f + (fLeft - fResX * 0.5f) / fScaleX - fMargin;
    const float x1 = fResX * 0.5f + (fRight - fResX * 0.5f) / fScaleX + fMargin;
    const float y0 = fResY * 0.5f - (fResY * 0.5f + fOffsetY) / fScaleY - fMargin;
    const float y1 = fResY * 0.5f + (fResY * 0.5f - fOffsetY) / fScaleY + fMargin;
    float v3Parent[3];
    Layer.pParent->GetPos(v3Parent);
    Layer.pOverlayFrame->SetPos(x0 - v3Parent[0], y0 - v3Parent[1], 0.0f);
    Layer.pOverlayFrame->SetOuterSize(static_cast<int32>(SDL_ceilf(x1 - x0)), static_cast<int32>(SDL_ceilf(y1 - y0)));
    return true;
}

bool PortMenuCreditsBackdrop(const ZCAMERA *pCamera)
{
    if (!pCamera || !g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    if (!pMenus || pMenus->GetNumOfWindows() <= 0)
        return false;
    if (pCamera != pMenus->*OBM_PRIVATE(XmlGuiBackgroundCam) && pCamera != pMenus->*OBM_PRIVATE(XmlGuiMenuCam))
        return false;
    IWindowInterface *pWindow = CameraWindow(pMenus, pCamera);
    const char *pszName = pWindow ? pWindow->GetName() : 0;
    return pszName && (!strcmp(pszName, "CreditsMenu") || !strcmp(pszName, "CreditsEndMenu"));
}

void PortPcMenuPageGrow(const ZCAMERA *pCamera, float *pfGrowX, float *pfGrowY)
{
    *pfGrowX = *pfGrowY = 1.0f;
    if (!pCamera || !(PortPcMenuOriginalLayout() || PortPcMenuXenonBriefing() || PortPcMenuXenonPremiss() || PortPcMenuXenonPostmiss()) ||
        !g_pGameData || !g_pGameData->GetMenuElements())
        return;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    if (!pMenus || pMenus->GetNumOfWindows() <= 0)
        return;
    float fWidth, fHeight;
    if (PcWindowPage(CameraWindow(pMenus, pCamera), &fWidth, &fHeight)) {
        *pfGrowX = fWidth / GPU_TARGET_WIDTH;
        *pfGrowY = fHeight / GPU_TARGET_HEIGHT;
    }
}

bool PortPcMenuScale(float *pfScaleX, float *pfScaleY)
{
    if (!g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    return pMenus && PortPcMenuCameraScale(pMenus->*OBM_PRIVATE(XmlGuiMenuCam), pfScaleX, pfScaleY);
}
