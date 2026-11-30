// Touch screen controls for Android and iOS when no controller is connected
// (touchcontrolssdl.h).
//
// Bridges SDL3 multi-touch events, Hitman: Blood Money's live gameplay and GUI
// state, direct menu hit-testing (PortMouseHit), platform haptics, and a
// Reprisal-styled custom vector ImDrawList overlay rendered at native DPI.

#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/debug/_sdl/debugui.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/gamedata.h"
#include "engine/enginedata/scene.h"
#include "engine/geomsextend/zitem.h"
#include "engine/mods/_sdl/modhooks.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/system/sysinterface.h"
#include "engine/zwindows/userevents.h"
#include "engine/zwindows/winsys.h"
#include "engine/zwindows/zcontrol.h"
#include "engine/zwindows/zlineobj.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/gui/_sdl/hudstylesdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "hitman3/gui/gui.h"
#include "hitman3/gui/ingamemenus.h"
#include "hitman3/gui/osd.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "imgui.h"
#include "mobile/haptics.h"
#include "openblood/crt.h"
#include <math.h>

#if defined(SDL_PLATFORM_ANDROID)
#include <jni.h>
#endif

extern ZSysInterface *g_pSysInterface;
extern ZEngineDataBase *g_pEngineData;
extern ZGameData *g_pGameData;

namespace {

enum {
    TOUCH_MENU_KEY_DOWN = 0x200
};

static const float PI_F = 3.14159265f;

static bool s_bDirectLookThisFrame = false;
static bool s_bInstinctThisFrame = false;
static uint64 s_lLastStepTicks = 0;
static SDL_Window *s_pLastWindow = 0;

// Direct menu tap press released on the next game frame, matching MenuMouseFrame.
static ZWINDOWS *s_pMenuTapWindows = 0;
static bool s_bMenuTapPressed = false;

// Optional desktop mouse-as-touch test hook (OPENBLOOD_TOUCH_MOUSE_TEST=1).
static int32 s_lMouseTest = -1;
static bool s_bMouseFingerDown = false;
static float s_fMouseLastX = 0.0f;
static float s_fMouseLastY = 0.0f;

static bool MouseTestEnabled()
{
    if (s_lMouseTest < 0) {
        const char *psz = SDL_getenv("OPENBLOOD_TOUCH_MOUSE_TEST");
        s_lMouseTest = (psz && psz[0] && SDL_strcmp(psz, "0") != 0) ? 1 : 0;
    }
    return s_lMouseTest != 0;
}

static void PlatformTriggerHaptic(int32 lStrength)
{
#if defined(SDL_PLATFORM_IOS)
    MobileTriggerHaptic(lStrength);
#elif defined(SDL_PLATFORM_ANDROID)
    JNIEnv *pEnv = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
    jobject Activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (pEnv && Activity) {
        jclass Class = pEnv->GetObjectClass(Activity);
        jmethodID Method = Class ? pEnv->GetMethodID(Class, "performTouchHaptic", "(I)V") : 0;
        if (Method)
            pEnv->CallVoidMethod(Activity, Method, static_cast<jint>(lStrength));
        if (pEnv->ExceptionCheck())
            pEnv->ExceptionClear();
        if (Class)
            pEnv->DeleteLocalRef(Class);
        pEnv->DeleteLocalRef(Activity);
    }
#else
    (void)lStrength;
#endif
}

static void EnsureHapticsRegistered()
{
    static bool s_bRegistered = false;
    if (!s_bRegistered) {
        s_bRegistered = true;
        TouchControlsSetHapticCallback(PlatformTriggerHaptic);
    }
}

static void FormatPromptLabel(const char *pszRaw, char *pszOut, size_t lOutSize)
{
    if (!pszOut || lOutSize == 0)
        return;
    pszOut[0] = 0;
    if (!pszRaw || !pszRaw[0])
        return;
    size_t lOut = 0;
    bool bInBrace = false;
    bool bPrevSpace = true;
    for (const char *p = pszRaw; *p && lOut + 1 < lOutSize; p++) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c == '{') {
            bInBrace = true;
            continue;
        }
        if (c == '}') {
            bInBrace = false;
            continue;
        }
        if (bInBrace)
            continue;
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!bPrevSpace && lOut + 1 < lOutSize) {
                pszOut[lOut++] = ' ';
                bPrevSpace = true;
            }
            continue;
        }
        if (c < 0x20)
            continue;
        pszOut[lOut++] = static_cast<char>(SDL_toupper(c));
        bPrevSpace = false;
    }
    while (lOut > 0 && pszOut[lOut - 1] == ' ')
        lOut--;
    pszOut[lOut] = 0;
}

static bool IsFirearmWeapon(ZItemWeapon *pWeapon)
{
    if (!pWeapon || !pWeapon->GetWeaponTemplate())
        return false;
    const WEAPONTYPE eType = pWeapon->GetWeaponTemplate()->GetWeaponType();
    return eType >= WT_PISTOL && eType <= WT_ROCKETLAUNCHER;
}

static bool IsInstinctModActive()
{
    const int32 lCount = SDL_min(ModManagerCount(), static_cast<int32>(MOD_MAX_COUNT));
    for (int32 i = 0; i < lCount; i++) {
        const SModInfo *pMod = ModManagerGet(i);
        if (pMod && pMod->bActive && SDL_strcmp(pMod->szId, "openblood.instinct") == 0)
            return true;
    }
    return false;
}

static void QueryViewport(SDL_Window *pWindow, STouchViewportSDL *pOut)
{
    SDL_zero(*pOut);
    if (!pWindow)
        pWindow = s_pLastWindow;
    if (!pWindow)
        return;
    int lW = 0;
    int lH = 0;
    SDL_GetWindowSize(pWindow, &lW, &lH);
    if (lW <= 0 || lH <= 0)
        return;
    pOut->fWidth = static_cast<float>(lW);
    pOut->fHeight = static_cast<float>(lH);

    SDL_Rect Safe;
    SDL_zero(Safe);
    if (SDL_GetWindowSafeArea(pWindow, &Safe) && Safe.w > 0 && Safe.h > 0) {
        pOut->fSafeLeft = static_cast<float>(SDL_max(0, Safe.x));
        pOut->fSafeTop = static_cast<float>(SDL_max(0, Safe.y));
        pOut->fSafeRight = static_cast<float>(SDL_max(0, lW - (Safe.x + Safe.w)));
        pOut->fSafeBottom = static_cast<float>(SDL_max(0, lH - (Safe.y + Safe.h)));
    }
}

static void QueryGameContext(STouchContextSDL *pCtx)
{
    SDL_zero(*pCtx);
    pCtx->eMode = TOUCH_MODE_HIDDEN;
    if (!g_pSysInterface || !g_pEngineData || !g_pGameData)
        return;

    // 1. Video movie playback (PSS / Bink).
    if (g_pSysInterface->m_bMoviePlaying) {
        pCtx->eMode = TOUCH_MODE_MOVIE;
        return;
    }

    // 2. Scene not loaded yet (loading screen).
    if (!g_pEngineData->m_pScene || !g_pEngineData->m_pScene->m_Loaded)
        return;

    const char *pszScene = g_pEngineData->GetSceneName();
    ZHM3GameData *pGame = static_cast<ZHM3GameData *>(g_pGameData);
    ZGui *pGui = pGame->GetGUI();
    ZOSD *pOsd = pGame->GetOSD();
    ZHitman3 *pHitman = pGame->GetHitman();
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements() ? g_pGameData->GetMenuElements()->GetXMLGUISystem() : 0;

    // 3. Newspaper / mission statistics scene.
    if (pszScene && SDL_strcasestr(pszScene, "_news") && (!pMenus || pMenus->GetNumOfWindows() == 0)) {
        pCtx->eMode = TOUCH_MODE_NEWSPAPER;
        return;
    }

    // 4. Pause Map open.
    if (pGui && pGui->IsMapOpen()) {
        pCtx->eMode = TOUCH_MODE_MAP;
        pCtx->bCompassVisible = !PortModHudElementHidden(MOD_HUD_COMPASS);
        return;
    }

    // 5. Inventory carousel open.
    const IWindowInterface *pTopWindow = (pMenus && pMenus->GetNumOfWindows() > 0) ? pMenus->GetTopWindow() : 0;
    const char *pszTopName = pTopWindow ? pTopWindow->GetName() : 0;
    const bool bInventoryWindow = (pGui && pGui->GetUIState().bInventoryOpen) ||
        (pszTopName && SDL_strcmp(pszTopName, "InventoryMenu") == 0);
    if (bInventoryWindow) {
        pCtx->eMode = TOUCH_MODE_INVENTORY;
        return;
    }

    // 6. Standard XML GUI menus (Title screen, Main menu, Pause menu, Briefing,
    // Loadout / Weapons, Save/Load, Dialogs, Mission Failed).
    if (pMenus && pMenus->GetNumOfWindows() > 0) {
        pCtx->eMode = TOUCH_MODE_MENU;
        if (pszTopName) {
            pCtx->bTitleScreen = SDL_strcasestr(pszTopName, "Title") != 0 || SDL_strcasestr(pszTopName, "PressStart") != 0 ||
                SDL_strcasestr(pszTopName, "Attract") != 0;
            pCtx->bCanTabNav = SDL_strcasestr(pszTopName, "Briefing") != 0 || SDL_strcasestr(pszTopName, "Weapon") != 0 ||
                SDL_strcasestr(pszTopName, "Upgrade") != 0 || SDL_strcasestr(pszTopName, "Custom") != 0;
        }
        return;
    }

    // 7. No Hitman in scene (e.g. front-end background without a window yet).
    if (!pHitman) {
        if (pszScene && (SDL_strcasestr(pszScene, "hitmanbloodmoney") || SDL_strcasestr(pszScene, "bootmenu"))) {
            pCtx->eMode = TOUCH_MODE_MENU;
            pCtx->bTitleScreen = true;
        }
        return;
    }

    // 8. Death / Last-Stand sequence.
    if (pHitman->IsDead() || pHitman->m_bDeathSequenceActive) {
        pCtx->eMode = TOUCH_MODE_DEATH;
        pCtx->bLastStand = pHitman->m_bDeathSequenceActive && !pHitman->IsDead();
        return;
    }

    // 9. In-engine cutsequence.
    if (pHitman->IsInCutsequence()) {
        pCtx->eMode = TOUCH_MODE_MOVIE;
        return;
    }

    // 10. Multi-action / pickup / container sub-menus open in HUD.
    if (pGui) {
        const sUIState &Ui = pGui->GetUIState();
        pCtx->bActionListOpen = Ui.bActionMenuOpen;
        pCtx->bPickupListOpen = Ui.bPickupOpen;
        pCtx->bContainerListOpen = Ui.bContainerMenuOpen;
        if (Ui.bActionMenuOpen || Ui.bPickupOpen || Ui.bContainerMenuOpen) {
            pCtx->eMode = TOUCH_MODE_ACTION_LIST;
            return;
        }
    }

    // 11. Active gameplay! Gather rich contextual state for smart buttons.
    pCtx->eMode = TOUCH_MODE_GAMEPLAY;
    pCtx->bCrouching = pHitman->IsCrouchSneakingMode(true);
    pCtx->bFirstPerson = pHitman->IsFirstPersonCamera();
    pCtx->bFirstPersonAllowed = pHitman->IsFirstPersonCameraAllowed();
    pCtx->bScoped = pHitman->IsInScopeMode();
    pCtx->bBinoculars = pHitman->IsInBinocularMode();
    pCtx->bKeyhole = pHitman->IsKeyholeCamera();
    pCtx->bInCloset = pHitman->IsInCloset();
    pCtx->bDragging = pHitman->IsDragging();
    pCtx->bHumanShield = pHitman->GetHumanShieldTarget() != 0;
    pCtx->bIsThrowing = pHitman->IsThrowingStuff();
    pCtx->bHasInstinct = IsInstinctModActive();
    pCtx->bCompassVisible = !PortModHudElementHidden(MOD_HUD_COMPASS);

    ZItem *pRHand = pHitman->GetRHandItem();
    ZItem *pLHand = pHitman->GetLHandItem();
    ZItemWeapon *pRWeapon = pHitman->GetRHandWeapon();
    pCtx->bHasWeapon = pHitman->IsWeaponInHands() || pRWeapon != 0;
    pCtx->bHasFirearm = IsFirearmWeapon(pRWeapon);
    pCtx->bHasItem = pRHand != 0 || pLHand != 0;
    pCtx->bCanThrow = (pRHand && pHitman->IsDropThrowItemAllowed(pRHand)) ||
        (pLHand && pHitman->IsDropThrowItemAllowed(pLHand));
    pCtx->bHasDrop = pCtx->bHasItem || pCtx->bDragging || pCtx->bHumanShield;

    if (pOsd) {
        if (ZActionMenu *pActionMenu = pOsd->GetActionMenu()) {
            const uint32 lCount = pActionMenu->m_ActionEntrys.Count();
            if (!pActionMenu->m_bDisabled && lCount >= 2) {
                pCtx->bHasAction = true;
                pCtx->bMultiAction = lCount > 2;
                ZStackArrayInsert<42, ZActionMenuBase::sActionEntry, float>::iterator it = pActionMenu->m_ActionEntrys.begin();
                if (it && (*it).m_pText && (*it).m_pText->GetText())
                    FormatPromptLabel((*it).m_pText->GetText(), pCtx->szActionLabel, sizeof(pCtx->szActionLabel));
            }
        }
        if (ZPickupMenu *pPickupMenu = pOsd->GetPickupMenu()) {
            const uint32 lCount = pPickupMenu->m_ActionEntrys.Count();
            if (!pPickupMenu->m_bDisabled && lCount >= 2) {
                pCtx->bHasPickup = true;
                pCtx->bMultiPickup = lCount > 2;
                ZStackArrayInsert<42, ZActionMenuBase::sActionEntry, float>::iterator it = pPickupMenu->m_ActionEntrys.begin();
                if (it && (*it).m_pText && (*it).m_pText->GetText())
                    FormatPromptLabel((*it).m_pText->GetText(), pCtx->szPickupLabel, sizeof(pCtx->szPickupLabel));
            }
        }
    }
}

static ZCONTROL *MenuControlAt(ZWINDOWS *pWindows, float fX, float fY)
{
    V2 vPos;
    vPos[0] = fX;
    vPos[1] = fY;
    ZGEOM *pGeom = ZGEOM::RefToPtr(PortMouseHit(pWindows, vPos));
    while (pGeom && !IsGeomType<ZCONTROL>(pGeom))
        pGeom = pGeom->Parent();
    return static_cast<ZCONTROL *>(pGeom);
}

static void ReleasePendingMenuTap()
{
    if (s_bMenuTapPressed && s_pMenuTapWindows) {
        ZXMLGUISystem *pMenus = (g_pGameData && g_pGameData->GetMenuElements())
            ? g_pGameData->GetMenuElements()->GetXMLGUISystem()
            : 0;
        ZWINDOWS *pLiveWindows = pMenus ? pMenus->GetSystem() : 0;
        if (s_pMenuTapWindows == pLiveWindows)
            ZWINDOWS::OnInput(eZW_SELECT, 0, s_pMenuTapWindows);
    }
    s_bMenuTapPressed = false;
    s_pMenuTapWindows = 0;
}

static void DispatchMenuTap(SDL_Window *pWindow, const STouchMenuTapSDL &Tap)
{
    if (!Tap.bPending || !pWindow || !g_pGameData || !g_pGameData->GetMenuElements())
        return;
    ZXMLGUISystem *pMenus = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    ZWINDOWS *pWindows = pMenus && pMenus->GetNumOfWindows() > 0 ? pMenus->GetSystem() : 0;
    if (!pWindows)
        return;
    float fLogicalX = 0.0f;
    float fLogicalY = 0.0f;
    if (!GpuWindowToLogical(pWindow, Tap.fWindowX, Tap.fWindowY, &fLogicalX, &fLogicalY))
        return;
    ZCONTROL *pControl = MenuControlAt(pWindows, fLogicalX, fLogicalY);
    if (!pControl)
        return;
    if (pControl != pWindows->GetFocusedControl())
        pControl->MouseEnter(false);
    if (!Tap.bFocusOnly) {
        if (ZWINDOWS::OnInput(eZW_SELECT, TOUCH_MENU_KEY_DOWN, pWindows)) {
            s_bMenuTapPressed = true;
            s_pMenuTapWindows = pWindows;
        }
    }
}

// ---------------------------------------------------------------------------
// Reprisal-styled custom vector renderer (ImDrawList)
// ---------------------------------------------------------------------------

static void DrawIconReticle(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    pList->AddCircle(C, r * 0.58f, lCol, 24, fThick);
    pList->AddCircleFilled(C, SDL_max(1.5f, r * 0.12f), lCol, 12);
    const float fIn = r * 0.34f;
    const float fOut = r * 0.92f;
    pList->AddLine(ImVec2(C.x - fOut, C.y), ImVec2(C.x - fIn, C.y), lCol, fThick);
    pList->AddLine(ImVec2(C.x + fIn, C.y), ImVec2(C.x + fOut, C.y), lCol, fThick);
    pList->AddLine(ImVec2(C.x, C.y - fOut), ImVec2(C.x, C.y - fIn), lCol, fThick);
    pList->AddLine(ImVec2(C.x, C.y + fIn), ImVec2(C.x, C.y + fOut), lCol, fThick);
}

static void DrawIconStrike(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    // Diagonal crossed blade / melee strike glyph.
    const float s = r * 0.65f;
    pList->AddLine(ImVec2(C.x - s, C.y + s), ImVec2(C.x + s, C.y - s), lCol, fThick * 1.2f);
    pList->AddLine(ImVec2(C.x - s * 0.65f, C.y - s * 0.65f), ImVec2(C.x + s * 0.65f, C.y + s * 0.65f), lCol, fThick);
    pList->AddCircle(C, r * 0.24f, lCol, 16, fThick * 0.9f);
}

static void DrawIconAction(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick, bool bMulti)
{
    // Tactile diamond + center node (Reprisal interact motif).
    const float s = r * 0.62f;
    ImVec2 aPts[4] = { ImVec2(C.x, C.y - s), ImVec2(C.x + s, C.y), ImVec2(C.x, C.y + s), ImVec2(C.x - s, C.y) };
    pList->AddPolyline(aPts, 4, lCol, ImDrawFlags_Closed, fThick);
    pList->AddCircleFilled(C, SDL_max(2.0f, r * 0.16f), lCol, 12);
    if (bMulti) {
        // Three subtle stacked dots below-right to indicate hold-for-list.
        const float fDotR = SDL_max(1.4f, r * 0.08f);
        const float fY = C.y + r * 0.86f;
        for (int i = -1; i <= 1; i++)
            pList->AddCircleFilled(ImVec2(C.x + i * fDotR * 3.0f, fY), fDotR, lCol, 8);
    }
}

static void DrawIconPickup(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    // Upward arrow rising from a tray.
    const float s = r * 0.58f;
    pList->AddLine(ImVec2(C.x, C.y + s * 0.45f), ImVec2(C.x, C.y - s * 0.72f), lCol, fThick);
    pList->AddLine(ImVec2(C.x - s * 0.52f, C.y - s * 0.18f), ImVec2(C.x, C.y - s * 0.76f), lCol, fThick);
    pList->AddLine(ImVec2(C.x + s * 0.52f, C.y - s * 0.18f), ImVec2(C.x, C.y - s * 0.76f), lCol, fThick);
    ImVec2 aTray[4] = {
        ImVec2(C.x - s * 0.78f, C.y + s * 0.28f),
        ImVec2(C.x - s * 0.78f, C.y + s * 0.78f),
        ImVec2(C.x + s * 0.78f, C.y + s * 0.78f),
        ImVec2(C.x + s * 0.78f, C.y + s * 0.28f)
    };
    pList->AddPolyline(aTray, 4, lCol, 0, fThick);
}

static void DrawIconSneak(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    // Double downward stealth chevrons.
    const float w = r * 0.56f;
    const float h = r * 0.30f;
    for (int i = 0; i < 2; i++) {
        const float fOff = (i == 0 ? -r * 0.24f : r * 0.20f);
        ImVec2 aPts[3] = {
            ImVec2(C.x - w, C.y + fOff - h * 0.4f),
            ImVec2(C.x, C.y + fOff + h * 0.6f),
            ImVec2(C.x + w, C.y + fOff - h * 0.4f)
        };
        pList->AddPolyline(aPts, 3, lCol, 0, fThick);
    }
}

static void DrawIconReload(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    const float fRad = r * 0.56f;
    pList->PathArcTo(C, fRad, -PI_F * 0.75f, PI_F * 0.85f, 20);
    pList->PathStroke(lCol, 0, fThick);
    // Arrowhead at the start of the arc.
    const float fAng = -PI_F * 0.75f;
    const ImVec2 Tip(C.x + SDL_cosf(fAng) * fRad, C.y + SDL_sinf(fAng) * fRad);
    const float a = r * 0.28f;
    pList->AddTriangleFilled(
        ImVec2(Tip.x - a * 0.4f, Tip.y - a * 0.9f),
        ImVec2(Tip.x + a * 0.9f, Tip.y - a * 0.1f),
        ImVec2(Tip.x - a * 0.5f, Tip.y + a * 0.6f),
        lCol);
}

static void DrawIconHolster(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick, bool bScopeExit)
{
    if (bScopeExit) {
        const float s = r * 0.48f;
        pList->AddLine(ImVec2(C.x - s, C.y - s), ImVec2(C.x + s, C.y + s), lCol, fThick * 1.15f);
        pList->AddLine(ImVec2(C.x + s, C.y - s), ImVec2(C.x - s, C.y + s), lCol, fThick * 1.15f);
        return;
    }
    // Minimal pistol silhouette + holster bar.
    const float s = r * 0.62f;
    ImVec2 aGun[5] = {
        ImVec2(C.x - s * 0.7f, C.y - s * 0.35f),
        ImVec2(C.x + s * 0.75f, C.y - s * 0.35f),
        ImVec2(C.x + s * 0.75f, C.y + s * 0.05f),
        ImVec2(C.x - s * 0.20f, C.y + s * 0.05f),
        ImVec2(C.x - s * 0.50f, C.y + s * 0.68f)
    };
    pList->AddPolyline(aGun, 5, lCol, 0, fThick);
    pList->AddLine(ImVec2(C.x - s * 0.75f, C.y - s * 0.35f), ImVec2(C.x - s * 0.50f, C.y + s * 0.68f), lCol, fThick);
}

static void DrawIconInventory(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    // Briefcase / equipment box icon (iconic Agent 47 motif).
    const float w = r * 0.64f;
    const float h = r * 0.44f;
    pList->AddRect(ImVec2(C.x - w, C.y - h * 0.65f), ImVec2(C.x + w, C.y + h * 1.05f), lCol, 2.0f, 0, fThick);
    pList->AddRect(ImVec2(C.x - w * 0.42f, C.y - h * 1.15f), ImVec2(C.x + w * 0.42f, C.y - h * 0.65f), lCol, 1.0f, 0, fThick);
    pList->AddLine(ImVec2(C.x - w, C.y + h * 0.12f), ImVec2(C.x + w, C.y + h * 0.12f), lCol, fThick * 0.8f);
}

static void DrawIconDrop(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    const float s = r * 0.56f;
    pList->AddLine(ImVec2(C.x, C.y - s * 0.72f), ImVec2(C.x, C.y + s * 0.48f), lCol, fThick);
    pList->AddLine(ImVec2(C.x - s * 0.48f, C.y + s * 0.02f), ImVec2(C.x, C.y + s * 0.52f), lCol, fThick);
    pList->AddLine(ImVec2(C.x + s * 0.48f, C.y + s * 0.02f), ImVec2(C.x, C.y + s * 0.52f), lCol, fThick);
    pList->AddLine(ImVec2(C.x - s * 0.72f, C.y + s * 0.80f), ImVec2(C.x + s * 0.72f, C.y + s * 0.80f), lCol, fThick);
}

static void DrawIconThrow(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    // Parabolic throw trajectory arc with arrowhead.
    const float s = r * 0.62f;
    ImVec2 aArc[5] = {
        ImVec2(C.x - s * 0.78f, C.y + s * 0.55f),
        ImVec2(C.x - s * 0.38f, C.y - s * 0.25f),
        ImVec2(C.x + s * 0.10f, C.y - s * 0.52f),
        ImVec2(C.x + s * 0.52f, C.y - s * 0.22f),
        ImVec2(C.x + s * 0.72f, C.y + s * 0.12f)
    };
    pList->AddPolyline(aArc, 5, lCol, 0, fThick);
    pList->AddTriangleFilled(
        ImVec2(C.x + s * 0.84f, C.y + s * 0.30f),
        ImVec2(C.x + s * 0.82f, C.y - s * 0.22f),
        ImVec2(C.x + s * 0.42f, C.y + s * 0.10f),
        lCol);
}

static void DrawIconInstinct(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick)
{
    // Stylized eye outline + diamond pupil.
    const float w = r * 0.74f;
    const float h = r * 0.44f;
    ImVec2 aTop[5] = {
        ImVec2(C.x - w, C.y),
        ImVec2(C.x - w * 0.45f, C.y - h),
        ImVec2(C.x, C.y - h * 1.15f),
        ImVec2(C.x + w * 0.45f, C.y - h),
        ImVec2(C.x + w, C.y)
    };
    ImVec2 aBot[5] = {
        ImVec2(C.x - w, C.y),
        ImVec2(C.x - w * 0.45f, C.y + h),
        ImVec2(C.x, C.y + h * 1.15f),
        ImVec2(C.x + w * 0.45f, C.y + h),
        ImVec2(C.x + w, C.y)
    };
    pList->AddPolyline(aTop, 5, lCol, 0, fThick);
    pList->AddPolyline(aBot, 5, lCol, 0, fThick);
    const float p = r * 0.25f;
    pList->AddQuadFilled(ImVec2(C.x, C.y - p), ImVec2(C.x + p, C.y), ImVec2(C.x, C.y + p), ImVec2(C.x - p, C.y), lCol);
}

static void DrawIconPlusMinus(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick, bool bPlus)
{
    const float s = r * 0.48f;
    pList->AddLine(ImVec2(C.x - s, C.y), ImVec2(C.x + s, C.y), lCol, fThick * 1.15f);
    if (bPlus)
        pList->AddLine(ImVec2(C.x, C.y - s), ImVec2(C.x, C.y + s), lCol, fThick * 1.15f);
}

static void DrawIconChevron(ImDrawList *pList, ImVec2 C, float r, ImU32 lCol, float fThick, int32 lDir)
{
    // lDir: 0 = up, 1 = right, 2 = down, 3 = left
    const float s = r * 0.45f;
    ImVec2 aPts[3];
    if (lDir == 0) {
        aPts[0] = ImVec2(C.x - s, C.y + s * 0.45f);
        aPts[1] = ImVec2(C.x, C.y - s * 0.55f);
        aPts[2] = ImVec2(C.x + s, C.y + s * 0.45f);
    } else if (lDir == 1) {
        aPts[0] = ImVec2(C.x - s * 0.45f, C.y - s);
        aPts[1] = ImVec2(C.x + s * 0.55f, C.y);
        aPts[2] = ImVec2(C.x - s * 0.45f, C.y + s);
    } else if (lDir == 2) {
        aPts[0] = ImVec2(C.x - s, C.y - s * 0.45f);
        aPts[1] = ImVec2(C.x, C.y + s * 0.55f);
        aPts[2] = ImVec2(C.x + s, C.y - s * 0.45f);
    } else {
        aPts[0] = ImVec2(C.x + s * 0.45f, C.y - s);
        aPts[1] = ImVec2(C.x - s * 0.55f, C.y);
        aPts[2] = ImVec2(C.x + s * 0.45f, C.y + s);
    }
    pList->AddPolyline(aPts, 3, lCol, 0, fThick * 1.15f);
}

static void DrawIconPause(ImDrawList *pList, ImVec2 C, float fH, ImU32 lCol)
{
    const float fBarW = SDL_max(2.2f, fH * 0.14f);
    const float fBarH = fH * 0.46f;
    const float fGap = fBarW * 1.25f;
    pList->AddRectFilled(ImVec2(C.x - fGap - fBarW * 0.5f, C.y - fBarH * 0.5f),
        ImVec2(C.x - fGap + fBarW * 0.5f, C.y + fBarH * 0.5f), lCol, 1.0f);
    pList->AddRectFilled(ImVec2(C.x + fGap - fBarW * 0.5f, C.y - fBarH * 0.5f),
        ImVec2(C.x + fGap + fBarW * 0.5f, C.y + fBarH * 0.5f), lCol, 1.0f);
}

static void DrawContextPill(ImDrawList *pList, ImVec2 Anchor, float fFontSize, const char *pszText, float fAlpha,
    uint32 lAccentRgb)
{
    if (!pszText || !pszText[0] || fAlpha <= 0.02f)
        return;
    ImFont *pFont = HudCondensed();
    const ImVec2 Size = HudTextSize(pFont, fFontSize, pszText);
    const float fPadX = fFontSize * 0.55f;
    const float fPadY = fFontSize * 0.22f;
    const float fRule = SDL_max(2.0f, fFontSize * 0.16f);
    const float fW = Size.x + fPadX * 2.0f + fRule;
    const float fH = Size.y + fPadY * 2.0f;
    const ImVec2 Min(Anchor.x - fW * 0.5f, Anchor.y - fH);
    const ImVec2 Max(Anchor.x + fW * 0.5f, Anchor.y);
    pList->AddRectFilled(Min, Max, HudColor(HUD_BLACK, 0.78f * fAlpha), 3.0f);
    pList->AddRectFilled(Min, ImVec2(Min.x + fRule, Max.y), HudColor(lAccentRgb, 0.95f * fAlpha), 2.0f);
    pList->AddRect(Min, Max, HudColor(HUD_WHITE, 0.18f * fAlpha), 3.0f, 0, 1.0f);
    HudText(pList, pFont, fFontSize, ImVec2(Min.x + fRule + fPadX, Min.y + fPadY), HudColor(HUD_WHITE, 0.96f * fAlpha),
        pszText);
}

static void DrawCircleTouchButton(ImDrawList *pList, const STouchButtonRectSDL &B, float fPress, float fGlobalOpacity,
    const STouchRenderSnapshotSDL &Snap)
{
    const float fAlpha = SDL_clamp(B.fAlpha * fGlobalOpacity, 0.0f, 1.0f);
    if (fAlpha <= 0.01f)
        return;

    const float fScale = 1.0f - 0.06f * fPress;
    const float fR = B.fW * fScale;
    const ImVec2 C(B.fX, B.fY);
    const bool bFire = B.eId == TOUCH_BTN_FIRE || B.eId == TOUCH_BTN_FIRE_LEFT;
    const uint32 lAccentRgb = bFire ? HUD_RED : (B.bActive ? HUD_YELLOW : HUD_RED);

    // Soft outer drop shadow for contrast on bright daylight levels.
    pList->AddCircleFilled(C, fR + 2.0f, HudColor(HUD_BLACK, 0.28f * fAlpha), 36);

    // Obsidian translucent body (brightens subtly with accent on press).
    pList->AddCircleFilled(C, fR, HudColor(HUD_BLACK, (0.48f + 0.24f * fPress) * fAlpha), 36);
    if (fPress > 0.01f)
        pList->AddCircleFilled(C, fR * 0.94f, HudColor(lAccentRgb, 0.26f * fPress * fAlpha), 36);
    else if (B.bActive)
        pList->AddCircleFilled(C, fR * 0.94f, HudColor(HUD_YELLOW, 0.14f * fAlpha), 36);

    // Crisp rim: crimson for Fire, gold for active toggles, ivory otherwise.
    uint32 lRimRgb = HUD_WHITE;
    float fRimAlpha = 0.42f;
    float fRimThick = SDL_max(1.4f, fR * 0.055f);
    if (fPress > 0.1f) {
        lRimRgb = lAccentRgb;
        fRimAlpha = 0.96f;
        fRimThick = SDL_max(2.0f, fR * 0.08f);
    } else if (B.bActive) {
        lRimRgb = HUD_YELLOW;
        fRimAlpha = 0.92f;
        fRimThick = SDL_max(1.8f, fR * 0.075f);
    } else if (bFire && B.bHighlighted) {
        lRimRgb = HUD_RED;
        fRimAlpha = 0.85f;
        fRimThick = SDL_max(1.8f, fR * 0.075f);
    } else if (B.bHighlighted) {
        lRimRgb = HUD_WHITE;
        fRimAlpha = 0.76f;
    }
    pList->AddCircle(C, fR, HudColor(lRimRgb, fRimAlpha * fAlpha), 36, fRimThick);
    if (B.bActive)
        pList->AddCircle(C, fR - fRimThick * 2.2f, HudColor(HUD_YELLOW, 0.42f * fAlpha), 32, 1.0f);

    // Throw charging ring.
    if (B.eId == TOUCH_BTN_THROW && Snap.fThrowCharge > 0.01f) {
        const float fStart = -PI_F * 0.5f;
        const float fEnd = fStart + PI_F * 2.0f * Snap.fThrowCharge;
        pList->PathArcTo(C, fR + 2.5f, fStart, fEnd, 28);
        pList->PathStroke(HudColor(Snap.fThrowCharge >= 0.98f ? HUD_YELLOW : HUD_RED, 0.95f * fAlpha), 0,
            SDL_max(2.5f, fR * 0.11f));
    }

    // Vector glyph centered inside the disc.
    const ImU32 lGlyphCol = HudColor(B.bActive ? HUD_YELLOW : HUD_WHITE, (0.88f + 0.12f * fPress) * fAlpha);
    const float fIconR = fR * 0.62f;
    const float fIconThick = SDL_max(1.6f, fR * 0.072f);
    switch (B.eId) {
    case TOUCH_BTN_FIRE:
    case TOUCH_BTN_FIRE_LEFT:
        if (Snap.Context.bHasFirearm || Snap.Context.bScoped || Snap.Context.bLastStand)
            DrawIconReticle(pList, C, fIconR, lGlyphCol, fIconThick);
        else
            DrawIconStrike(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_ACTION:
        DrawIconAction(pList, C, fIconR, lGlyphCol, fIconThick, Snap.Context.bMultiAction);
        break;
    case TOUCH_BTN_PICKUP:
        DrawIconPickup(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_SNEAK:
        DrawIconSneak(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_RELOAD:
        DrawIconReload(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_HOLSTER:
        DrawIconHolster(pList, C, fIconR, lGlyphCol, fIconThick, Snap.Context.bScoped || Snap.Context.bBinoculars);
        break;
    case TOUCH_BTN_INVENTORY:
        DrawIconInventory(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_DROP:
        DrawIconDrop(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_THROW:
        DrawIconThrow(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_INSTINCT:
        DrawIconInstinct(pList, C, fIconR, lGlyphCol, fIconThick);
        break;
    case TOUCH_BTN_ZOOM_IN:
    case TOUCH_BTN_MAP_ZOOM_IN:
    case TOUCH_BTN_NEWS_ZOOM_IN:
        DrawIconPlusMinus(pList, C, fIconR, lGlyphCol, fIconThick, true);
        break;
    case TOUCH_BTN_ZOOM_OUT:
    case TOUCH_BTN_MAP_ZOOM_OUT:
    case TOUCH_BTN_NEWS_ZOOM_OUT:
        DrawIconPlusMinus(pList, C, fIconR, lGlyphCol, fIconThick, false);
        break;
    case TOUCH_BTN_LIST_UP:
        DrawIconChevron(pList, C, fIconR, lGlyphCol, fIconThick, 0);
        break;
    case TOUCH_BTN_LIST_DOWN:
        DrawIconChevron(pList, C, fIconR, lGlyphCol, fIconThick, 2);
        break;
    default:
        break;
    }

    // Live context action / pickup pill above the button when active.
    if (B.eId == TOUCH_BTN_ACTION && Snap.Context.bHasAction && Snap.Context.szActionLabel[0]) {
        DrawContextPill(pList, ImVec2(C.x, C.y - fR - 5.0f), SDL_max(10.0f, fR * 0.42f), Snap.Context.szActionLabel,
            fAlpha, HUD_RED);
    } else if (B.eId == TOUCH_BTN_PICKUP && Snap.Context.bHasPickup && Snap.Context.szPickupLabel[0]) {
        DrawContextPill(pList, ImVec2(C.x, C.y - fR - 5.0f), SDL_max(10.0f, fR * 0.42f), Snap.Context.szPickupLabel,
            fAlpha, HUD_YELLOW);
    } else if (B.pszLabel && B.pszLabel[0] &&
        (B.eId == TOUCH_BTN_DROP || B.eId == TOUCH_BTN_THROW || B.eId == TOUCH_BTN_SNEAK || B.eId == TOUCH_BTN_INSTINCT ||
            B.eId == TOUCH_BTN_HOLSTER || B.eId == TOUCH_BTN_INVENTORY || B.eId == TOUCH_BTN_RELOAD)) {
        // Subtle compact condensed micro-caption under the disc.
        ImFont *pFont = HudCondensed();
        const float fTextSize = SDL_max(9.0f, fR * 0.40f);
        const ImVec2 TSize = HudTextSize(pFont, fTextSize, B.pszLabel);
        const ImVec2 TPos(C.x - TSize.x * 0.5f, C.y + fR + 2.0f);
        HudText(pList, pFont, fTextSize, ImVec2(TPos.x + 1.0f, TPos.y + 1.0f), HudColor(HUD_BLACK, 0.72f * fAlpha),
            B.pszLabel);
        HudText(pList, pFont, fTextSize, TPos, HudColor(B.bActive ? HUD_YELLOW : HUD_WHITE, 0.78f * fAlpha), B.pszLabel);
    }
}

static void DrawPillTouchButton(ImDrawList *pList, const STouchButtonRectSDL &B, float fPress, float fGlobalOpacity)
{
    const float fAlpha = SDL_clamp(B.fAlpha * fGlobalOpacity, 0.0f, 1.0f);
    if (fAlpha <= 0.01f)
        return;

    const float fShrink = 1.5f * fPress;
    const ImVec2 Min(B.fX + fShrink, B.fY + fShrink);
    const ImVec2 Max(B.fX + B.fW - fShrink, B.fY + B.fH - fShrink);
    const ImVec2 C((Min.x + Max.x) * 0.5f, (Min.y + Max.y) * 0.5f);
    const float fH = Max.y - Min.y;
    const float fRound = 4.0f;

    pList->AddRectFilled(ImVec2(Min.x - 1.0f, Min.y - 1.0f), ImVec2(Max.x + 1.0f, Max.y + 1.0f),
        HudColor(HUD_BLACK, 0.25f * fAlpha), fRound + 1.0f);
    pList->AddRectFilled(Min, Max, HudColor(HUD_BLACK, (0.58f + 0.26f * fPress) * fAlpha), fRound);

    const uint32 lRuleRgb = B.bActive ? HUD_YELLOW : HUD_RED;
    if (fPress > 0.01f)
        pList->AddRectFilled(Min, Max, HudColor(lRuleRgb, 0.28f * fPress * fAlpha), fRound);

    // Signature Reprisal bottom crimson/gold accent rule on highlighted or pressed pills.
    if (B.bHighlighted || B.bActive || fPress > 0.05f) {
        const float fRuleH = SDL_max(2.0f, fH * 0.10f);
        pList->AddRectFilled(ImVec2(Min.x, Max.y - fRuleH), Max, HudColor(lRuleRgb, 0.92f * fAlpha), 1.0f);
    }
    pList->AddRect(Min, Max, HudColor(B.bActive ? HUD_YELLOW : HUD_WHITE, (0.34f + 0.40f * fPress) * fAlpha), fRound, 0,
        1.15f);

    const ImU32 lCol = HudColor(B.bActive ? HUD_YELLOW : HUD_WHITE, 0.94f * fAlpha);
    if (B.eId == TOUCH_BTN_PAUSE && B.pszLabel && SDL_strcmp(B.pszLabel, "PAUSE") == 0) {
        DrawIconPause(pList, C, fH, lCol);
        return;
    }
    if (B.eId == TOUCH_BTN_INV_PREV || B.eId == TOUCH_BTN_MENU_LEFT) {
        DrawIconChevron(pList, C, SDL_min(B.fW, B.fH) * 0.45f, lCol, 2.0f, 3);
        return;
    }
    if (B.eId == TOUCH_BTN_INV_NEXT || B.eId == TOUCH_BTN_MENU_RIGHT) {
        DrawIconChevron(pList, C, SDL_min(B.fW, B.fH) * 0.45f, lCol, 2.0f, 1);
        return;
    }
    if (B.eId == TOUCH_BTN_MENU_UP) {
        DrawIconChevron(pList, C, SDL_min(B.fW, B.fH) * 0.45f, lCol, 2.0f, 0);
        return;
    }
    if (B.eId == TOUCH_BTN_MENU_DOWN) {
        DrawIconChevron(pList, C, SDL_min(B.fW, B.fH) * 0.45f, lCol, 2.0f, 2);
        return;
    }

    if (B.pszLabel && B.pszLabel[0]) {
        ImFont *pFont = HudCondensed();
        const float fFontSize = SDL_clamp(fH * 0.54f, 11.0f, 22.0f);
        const ImVec2 Size = HudTextSize(pFont, fFontSize, B.pszLabel);
        HudText(pList, pFont, fFontSize, ImVec2(C.x - Size.x * 0.5f, C.y - Size.y * 0.5f), lCol, B.pszLabel);
    }
}

static void DrawThumbstick(ImDrawList *pList, const STouchStickStateSDL &St, float fGlobalOpacity)
{
    if (!St.bVisible)
        return;

    const float fIdleAlpha = Settings().bTouchFloatingStick ? 0.40f : 0.72f;
    const float fAlpha = SDL_clamp((St.bActive ? 0.96f : fIdleAlpha) * fGlobalOpacity, 0.0f, 1.0f);
    const ImVec2 Origin(St.fOriginX, St.fOriginY);
    const ImVec2 Thumb(St.fThumbX, St.fThumbY);
    const float fR = St.fRadius;

    // Outer base disc & walk/run boundary rings.
    pList->AddCircleFilled(Origin, fR, HudColor(HUD_BLACK, (St.bActive ? 0.34f : 0.22f) * fAlpha), 48);
    pList->AddCircle(Origin, fR, HudColor(HUD_WHITE, (St.bActive ? 0.46f : 0.34f) * fAlpha), 48, 1.5f);
    // Inner stealth walk threshold ring (62% of radius matches Blood Money's 0.6 run threshold).
    pList->AddCircle(Origin, fR * 0.62f, HudColor(HUD_WHITE, (St.bActive ? 0.18f : 0.10f) * fAlpha), 36, 1.0f);

    // Four crisp cardinal ticks on the outer rim.
    const float fTick = fR * 0.10f;
    const ImU32 lTickCol = HudColor(HUD_WHITE, 0.35f * fAlpha);
    pList->AddLine(ImVec2(Origin.x, Origin.y - fR), ImVec2(Origin.x, Origin.y - fR + fTick), lTickCol, 1.4f);
    pList->AddLine(ImVec2(Origin.x, Origin.y + fR), ImVec2(Origin.x, Origin.y + fR - fTick), lTickCol, 1.4f);
    pList->AddLine(ImVec2(Origin.x - fR, Origin.y), ImVec2(Origin.x - fR + fTick, Origin.y), lTickCol, 1.4f);
    pList->AddLine(ImVec2(Origin.x + fR, Origin.y), ImVec2(Origin.x + fR - fTick, Origin.y), lTickCol, 1.4f);

    // Crimson directional glow arc along the rim when deflecting.
    if (St.bActive && St.fMagnitude > 0.05f) {
        const float fAngle = SDL_atan2f(St.fThumbY - St.fOriginY, St.fThumbX - St.fOriginX);
        const float fSpan = 0.55f;
        const bool bRunning = St.fMagnitude > 0.58f;
        pList->PathArcTo(Origin, fR, fAngle - fSpan, fAngle + fSpan, 16);
        pList->PathStroke(HudColor(bRunning ? HUD_RED : HUD_YELLOW, 0.88f * fAlpha), 0, bRunning ? 3.2f : 2.4f);
    }

    // Floating glass thumb puck.
    const float fPuckR = fR * 0.40f;
    pList->AddCircleFilled(Thumb, fPuckR + 2.0f, HudColor(HUD_BLACK, 0.32f * fAlpha), 28);
    pList->AddCircleFilled(Thumb, fPuckR, HudColor(HUD_BLACK, (St.bActive ? 0.72f : 0.48f) * fAlpha), 28);
    pList->AddCircle(Thumb, fPuckR,
        HudColor(St.bActive && St.fMagnitude > 0.58f ? HUD_RED : HUD_WHITE, (St.bActive ? 0.92f : 0.55f) * fAlpha), 28,
        St.bActive ? 2.0f : 1.4f);
    pList->AddCircleFilled(Thumb, fPuckR * 0.28f, HudColor(HUD_WHITE, (St.bActive ? 0.75f : 0.35f) * fAlpha), 16);
}

static void DrawModeBannerHint(ImDrawList *pList, const STouchViewportSDL &V, const char *pszText, float fAlpha)
{
    if (!pszText || !pszText[0] || fAlpha <= 0.02f)
        return;
    const float fFontSize = SDL_clamp(V.fHeight * 0.032f, 11.0f, 18.0f);
    ImFont *pFont = HudCondensed();
    const ImVec2 Size = HudTextSize(pFont, fFontSize, pszText);
    const float fPadX = fFontSize * 0.8f;
    const float fPadY = fFontSize * 0.28f;
    const float fY = SDL_max(V.fSafeTop + 8.0f, 10.0f);
    const ImVec2 Min((V.fWidth - Size.x) * 0.5f - fPadX, fY);
    const ImVec2 Max((V.fWidth + Size.x) * 0.5f + fPadX, fY + Size.y + fPadY * 2.0f);
    HudBand(pList, Min, Max, SDL_max(1.5f, fFontSize * 0.12f), 0.78f * fAlpha);
    HudText(pList, pFont, fFontSize, ImVec2(Min.x + fPadX, Min.y + fPadY), HudColor(HUD_WHITE, 0.92f * fAlpha), pszText);
}

} // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

bool TouchControlsSupported()
{
    return TouchControlsCoreSupported();
}

bool TouchControlsActive()
{
    return TouchControlsCoreActive(DebugUiIsOpen());
}

void TouchControlsSceneUnload()
{
    s_bMenuTapPressed = false;
    s_pMenuTapWindows = 0;
}

void TouchControlsReset()
{
    ReleasePendingMenuTap();
    TouchControlsCoreReset();
    s_bDirectLookThisFrame = false;
    s_bInstinctThisFrame = false;
    s_bMouseFingerDown = false;
}

void TouchControlsNotifyGamepadConnected(bool bConnected)
{
    TouchControlsCoreSetGamepadConnected(bConnected);
}

void TouchControlsNotifyExternalInput()
{
    TouchControlsCoreSetExternalInput(true);
}

bool TouchControlsHandleEvent(const SDL_Event &Event, SDL_Window *pWindow)
{
    EnsureHapticsRegistered();
    if (!TouchControlsSupported())
        return false;
    if (pWindow)
        s_pLastWindow = pWindow;
    else
        pWindow = s_pLastWindow;

    // Android hardware Back button maps cleanly to Back/Pause when touch is active.
    if (Event.type == SDL_EVENT_KEY_DOWN && !Event.key.repeat && Event.key.scancode == SDL_SCANCODE_AC_BACK &&
        TouchControlsActive()) {
        TouchControlsCoreBackButton();
        return true;
    }

    // Wake touch controls immediately on any finger down (even if external KBM was used).
    const bool bFingerEvent = Event.type == SDL_EVENT_FINGER_DOWN || Event.type == SDL_EVENT_FINGER_MOTION ||
        Event.type == SDL_EVENT_FINGER_UP || Event.type == SDL_EVENT_FINGER_CANCELED;
    if (bFingerEvent) {
        if (DebugUiIsOpen())
            return false;
        if (Settings().lTouchControls == TOUCH_CONTROLS_OFF)
            return false;
        if (Settings().lTouchControls == TOUCH_CONTROLS_AUTO && !TouchControlsCoreActive(false)) {
            // If only paused by external input (no physical gamepad), wake on finger down.
            if (Event.type == SDL_EVENT_FINGER_DOWN)
                TouchControlsCoreSetExternalInput(false);
        }
        if (!TouchControlsActive())
            return false;
        int lW = 0;
        int lH = 0;
        if (pWindow)
            SDL_GetWindowSize(pWindow, &lW, &lH);
        if (lW <= 0 || lH <= 0)
            return false;
        const float fW = static_cast<float>(lW);
        const float fH = static_cast<float>(lH);
        const float fX = Event.tfinger.x * fW;
        const float fY = Event.tfinger.y * fH;
        const float fDx = Event.tfinger.dx * fW;
        const float fDy = Event.tfinger.dy * fH;
        const uint64 lNowMs = SDL_GetTicks();
        if (Event.type == SDL_EVENT_FINGER_DOWN)
            return TouchControlsCoreFingerDown(Event.tfinger.fingerID, fX, fY, lNowMs);
        if (Event.type == SDL_EVENT_FINGER_MOTION)
            return TouchControlsCoreFingerMotion(Event.tfinger.fingerID, fX, fY, fDx, fDy, lNowMs);
        return TouchControlsCoreFingerUp(Event.tfinger.fingerID, fX, fY, Event.type == SDL_EVENT_FINGER_CANCELED, lNowMs);
    }

    // Opt-in desktop mouse-as-touch testing (OPENBLOOD_TOUCH_MOUSE_TEST=1).
    if (MouseTestEnabled() && TouchControlsActive()) {
        const SDL_FingerID kMouseFinger = 1;
        const uint64 lNowMs = SDL_GetTicks();
        if (Event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && Event.button.button == SDL_BUTTON_LEFT) {
            s_bMouseFingerDown = true;
            s_fMouseLastX = Event.button.x;
            s_fMouseLastY = Event.button.y;
            return TouchControlsCoreFingerDown(kMouseFinger, Event.button.x, Event.button.y, lNowMs);
        }
        if (Event.type == SDL_EVENT_MOUSE_MOTION && s_bMouseFingerDown) {
            const float fDx = Event.motion.x - s_fMouseLastX;
            const float fDy = Event.motion.y - s_fMouseLastY;
            s_fMouseLastX = Event.motion.x;
            s_fMouseLastY = Event.motion.y;
            return TouchControlsCoreFingerMotion(kMouseFinger, Event.motion.x, Event.motion.y, fDx, fDy, lNowMs);
        }
        if (Event.type == SDL_EVENT_MOUSE_BUTTON_UP && Event.button.button == SDL_BUTTON_LEFT && s_bMouseFingerDown) {
            s_bMouseFingerDown = false;
            return TouchControlsCoreFingerUp(kMouseFinger, Event.button.x, Event.button.y, false, lNowMs);
        }
    }

    return false;
}

void TouchControlsBeginFrame(SDL_Window *pWindow)
{
    EnsureHapticsRegistered();
    ReleasePendingMenuTap();
    if (pWindow)
        s_pLastWindow = pWindow;
    else
        pWindow = s_pLastWindow;

    const uint64 lNow = SDL_GetTicksNS();
    float fDt = 1.0f / 60.0f;
    if (s_lLastStepTicks != 0 && lNow > s_lLastStepTicks)
        fDt = static_cast<float>(static_cast<double>(lNow - s_lLastStepTicks) / 1e9);
    s_lLastStepTicks = lNow;

    if (!TouchControlsActive()) {
        s_bDirectLookThisFrame = false;
        s_bInstinctThisFrame = false;
        return;
    }

    STouchViewportSDL Viewport;
    QueryViewport(pWindow, &Viewport);
    STouchContextSDL Context;
    QueryGameContext(&Context);

    STouchMenuTapSDL MenuTap;
    SDL_zero(MenuTap);
    TouchControlsCoreStepFrame(Viewport, Context, fDt, &MenuTap);
    if (MenuTap.bPending)
        DispatchMenuTap(pWindow, MenuTap);
}

void TouchControlsApply(bool *pbButtons, float *pfAxes)
{
    s_bDirectLookThisFrame = false;
    s_bInstinctThisFrame = false;
    if (!TouchControlsActive())
        return;
    TouchControlsCoreSample(pbButtons, pfAxes, &s_bDirectLookThisFrame, &s_bInstinctThisFrame);
}

bool TouchControlsDirectLookActive()
{
    return TouchControlsActive() && s_bDirectLookThisFrame;
}

bool TouchControlsModBindingHeld(const char *pszModId, const char *pszBindingId)
{
    if (!TouchControlsActive() || !s_bInstinctThisFrame)
        return false;
    return pszModId && pszBindingId && SDL_strcmp(pszModId, "openblood.instinct") == 0 &&
        SDL_strcmp(pszBindingId, "instinct") == 0;
}

void TouchControlsDraw()
{
    if (!TouchControlsActive())
        return;

    STouchRenderSnapshotSDL Snap;
    TouchControlsCoreGetSnapshot(&Snap);
    if (Snap.eMode == TOUCH_MODE_HIDDEN || Snap.Viewport.fWidth <= 1.0f || Snap.Viewport.fHeight <= 1.0f)
        return;

    ImDrawList *pList = ImGui::GetForegroundDrawList();
    if (!pList)
        return;

    const float fOpacity = SDL_clamp(Settings().fTouchOpacity, 0.2f, 1.0f);

    // 1. Movement thumbstick (gameplay).
    DrawThumbstick(pList, Snap.Stick, fOpacity);

    // 2. Context-aware buttons (circles and pills).
    for (int32 i = 0; i < TOUCH_BTN_COUNT; i++) {
        const STouchButtonRectSDL &B = Snap.aButtons[i];
        if (!B.bVisible)
            continue;
        if (B.bCircle)
            DrawCircleTouchButton(pList, B, Snap.afButtonPress[i], fOpacity, Snap);
        else
            DrawPillTouchButton(pList, B, Snap.afButtonPress[i], fOpacity);
    }

    // 3. Subtle mode guidance headers for Inventory and Pause Map.
    if (Snap.eMode == TOUCH_MODE_INVENTORY)
        DrawModeBannerHint(pList, Snap.Viewport, "SWIPE TO BROWSE   |   TAP EQUIP", fOpacity);
    else if (Snap.eMode == TOUCH_MODE_MAP)
        DrawModeBannerHint(pList, Snap.Viewport, "DRAG TO PAN   |   PINCH TO ZOOM", fOpacity);

    // 4. Tactile expanding tap ripples (menus).
    for (int32 i = 0; i < 4; i++) {
        const STouchRippleSDL &R = Snap.aRipples[i];
        if (!R.bActive)
            continue;
        const float t = SDL_clamp(R.fAge / 0.35f, 0.0f, 1.0f);
        const float fRad = 8.0f + 26.0f * t;
        const float fA = (1.0f - t) * (1.0f - t) * 0.75f * fOpacity;
        pList->AddCircle(ImVec2(R.fX, R.fY), fRad, HudColor(HUD_RED, fA), 24, 2.0f);
        pList->AddCircle(ImVec2(R.fX, R.fY), fRad * 0.65f, HudColor(HUD_WHITE, fA * 0.8f), 20, 1.2f);
    }
}
