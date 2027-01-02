// The action, pickup and drop menus display the bound key or pad button.
// With the PC layout the key goes on the scene's key cap (PortDrawPcKeyCap).
// Controller prompts on PC and Xbox data use the font's icon page.
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "engine/geomsextend/zfactoryproducer.h"
#include "engine/zwindows/winevent.h"
#include "hitman3/gui/ingamemenus.h"
#include "hitman3/gui/osd.h"
#include "engine/geomsbase/zgeom.h"
#include "engine/geomsbase/zgroup.h"
#include "engine/geomsextend/zitem.h"
#include "engine/zwindows/zwinpic.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/characters/hm3items.h"
#include "engine/zwindows/zlineobj.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/enginedata/gamedata.h"
#include "engine/audio/sounddefowner.h"
#include "hitman3/gui/osdsound.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/locale.h"
#include "engine/system/sysinterface.h"
#include "engine/globals/globals.h"
#include "engine/fysix/fysix_vector.h"
#include "engine/geomsextend/zactor.h"
#include "openblood/crt.h"
#include "engine/system/sysinput.h"
#include "engine/zwindows/winsys.h"
#include "engine/zstdlib/ccom.h"
#include "engine/zstdlib/zstring.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "engine/system/_sdl/portoverride.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/pcdata/pcpadglyphs.h"
#include "hitman3/gui/_sdl/pclayoutsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "hitman3/gui/_sdl/pchudsdl.h"

#include <SDL3/SDL.h>

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

// The key label of an action menu: two line objects (text and its shadow, as the
// menu entries draw them) taken from the GUI's pool and kept in the group that holds
// the button picture. ActiveLineObjectsGroup would not do: PostInit hands that
// group's objects back to the pool.
struct SPortKeyLabel {
    const ZActionMenuFade *pMenu;
    const char *pszKeyAction;
    ZLINEOBJ *pKeyText;
    ZLINEOBJ *pKeyTextOutline;
    char szKeyText[32];
    // The PC version's key cap (pc_layout): the wide cap for a key name of two
    // or more letters, and the key's name and its shadow written on the cap
    // (BigButtonSymbol, ButtonSymbolChar and its outline; null where the
    // scene has none).
    ZWINPIC *pBigCap;
    ZCHAROBJ *pCapText;
    ZCHAROBJ *pCapTextOutline;
    char szCapText[8];
    bool bWideCap;
    uint32 lLastUse;
};

static SPortKeyLabel s_aKeyLabels[8];
static uint32 s_lKeyLabelUses;

typedef const char *PortGetIconFn(const char *pszIcon, bool bUpperCase);
OBM_PRIVATE_MEMBER(GameDataGetIcon, ZGameData, PortGetIconFn, GetIcon);

// Each scene has its own three menus (action, pickup, drop) and nothing tells the
// table when a scene's menus go, so a new menu takes the entry used longest ago:
// the menus on screen look theirs up every frame and keep them. (The table used to
// hand out free entries only, and the menus of a fourth scene at new addresses got
// no key labels.)
static SPortKeyLabel *KeyLabel(const ZActionMenuFade *pMenu)
{
    SPortKeyLabel *pOldest = &s_aKeyLabels[0];
    s_lKeyLabelUses++;
    for (int32 i = 0; i != 8; i++) {
        if (s_aKeyLabels[i].pMenu == pMenu) {
            s_aKeyLabels[i].lLastUse = s_lKeyLabelUses;
            return &s_aKeyLabels[i];
        }
        if (s_aKeyLabels[i].lLastUse < pOldest->lLastUse)
            pOldest = &s_aKeyLabels[i];
    }
    SDL_zero(*pOldest);
    pOldest->pMenu = pMenu;
    pOldest->lLastUse = s_lKeyLabelUses;
    return pOldest;
}

static void PortSetKeyAction(ZActionMenuFade *pMenu, const char *pszAction)
{
    KeyLabel(pMenu)->pszKeyAction = pszAction;
}

static void PortResetKeyLabel(ZActionMenuFade *pMenu)
{
    SPortKeyLabel *pLabel = KeyLabel(pMenu);
    pLabel->pKeyText = 0;
    pLabel->pKeyTextOutline = 0;
    pLabel->szKeyText[0] = 0;
    pLabel->pBigCap = 0;
    pLabel->pCapText = 0;
    pLabel->pCapTextOutline = 0;
    pLabel->szCapText[0] = 0;
    pLabel->bWideCap = false;
}

static ZCHAROBJ *PortCapText(REF rText, uint8 lPriority)
{
    ZGEOM *pGeom = ZGEOM::RefToPtr(rText);
    if (!pGeom)
        return 0;
    ZCHAROBJ *pText = static_cast<ZCHAROBJ *>(pGeom);
    pText->SetPriority(lPriority);
    pText->SetAlignment(ZWINOBJ::ALIGNMENT_Top_Right);
    return pText;
}

// The PC version's key caps (ZActionMenuBase::ConvertInputRefs PC 0x668ad0,
// ZDropDisplay::ConvertInputRefs 0x668e80): the scenes' BigButtonSymbol,
// ButtonSymbolChar and ButtonSymbolCharOutline, which the PS2 code never reads.
// The PC gives the text priority 13 and its shadow 12, and the drop display's
// text the colour 0xffececec and its shadow black.
static void PortSetPcCaps(ZActionMenuFade *pMenu, REF rBigCap, REF rText, REF rTextOutline, bool bColor)
{
    SPortKeyLabel *pLabel = KeyLabel(pMenu);
    pLabel->pBigCap = static_cast<ZWINPIC *>(ZGEOM::RefToPtr(rBigCap));
    pLabel->pCapText = PortCapText(rText, 13);
    pLabel->pCapTextOutline = PortCapText(rTextOutline, 12);
    if (bColor && pLabel->pCapText && pLabel->pCapTextOutline) {
        pLabel->pCapText->SetColor(0xffececec);
        pLabel->pCapTextOutline->SetColor(0);
    }
}

// The name the PC writes on a key cap (PC 0x66d9e0): the key's name in capitals,
// cut to its first three letters, except that Space, the pick-up key by
// default, reads AllLevels/Interface/KeyConfiguration/PickupSPC ("SPC").
static void PortCapName(const char *pszKey, char *pszOut, size_t lSize)
{
    char szName[32];
    size_t lLength = 0;
    for (const char *p = pszKey; *p && lLength + 1 < sizeof(szName); p++) {
        if (*p == '[' || *p == ']')
            continue;
        szName[lLength++] = static_cast<char>(SDL_toupper(static_cast<unsigned char>(*p)));
    }
    szName[lLength] = 0;
    if (strcmp(szName, "SPACE") == 0) {
        const char *pszSpc = 0;
        ResourceCollection *pLocale = g_pEngineData ? g_pEngineData->m_pLocaleResources : 0;
        if (pLocale && pLocale->HasResource("AllLevels/Interface/KeyConfiguration/PickupSPC"))
            pszSpc = pLocale->GetResourceText("AllLevels/Interface/KeyConfiguration/PickupSPC", "");
        SDL_strlcpy(pszOut, pszSpc && *pszSpc ? pszSpc : "SPC", lSize);
        return;
    }
    if (lLength > 3)
        szName[3] = 0;
    SDL_strlcpy(pszOut, szName, lSize);
}

// The PC version's key cap shows for this menu (PortDrawPcKeyCap).
static bool PortPcCapShown(ZActionMenuFade *pMenu)
{
    SPortKeyLabel *pLabel = KeyLabel(pMenu);
    if (!pLabel->pszKeyAction || !pMenu->m_pButtonSymbol || !pLabel->pCapText || !pLabel->pCapTextOutline)
        return false;
    if (!PortPcLayout() || !InputKeyboardPrompts())
        return false;
    const char *pszKey = InputPromptLabel(pLabel->pszKeyAction);
    return pszKey && *pszKey;
}

// Draws the PC version's key cap with the key's name on it, the cap's top left
// at p0; false when the scene has no cap text or the pad is in use, so the port's
// own label or the picture shows instead. ZActionMenuBase::Draw (PC 0x66a850)
// draws the cap at (x, y - 1), the name at (x + 4, y + 13) and its shadow at
// (x + 5, y + 14); ZDropDisplay::Draw (0x668d30, positions from Init2 0x66a3e0)
// one lower.
static bool PortDrawPcKeyCap(ZActionMenuFade *pMenu, SPortKeyLabel *pLabel, const char *pszKey, ZDrawBuffer *pDrawBuffer,
    ZCameraSpace *pCameraSpace, const float *m0, const float *p0)
{
    if (!PortPcLayout() || !InputKeyboardPrompts() || !pLabel->pCapText || !pLabel->pCapTextOutline)
        return false;
    char szCap[8];
    PortCapName(pszKey, szCap, sizeof(szCap));
    if (strcmp(pLabel->szCapText, szCap) != 0) {
        SDL_strlcpy(pLabel->szCapText, szCap, sizeof(pLabel->szCapText));
        pLabel->pCapText->SetText(pLabel->szCapText);
        pLabel->pCapTextOutline->SetText(pLabel->szCapText);
        pLabel->bWideCap = strlen(szCap) >= 2;
    }
    uint8 lAlpha = pMenu->m_pButtonSymbol->GetAlpha();
    ZWINPIC *pCap = pLabel->bWideCap && pLabel->pBigCap ? pLabel->pBigCap : pMenu->m_pButtonSymbol;
    if (pCap != pMenu->m_pButtonSymbol)
        pCap->SetAlpha(lAlpha);
    pLabel->pCapText->SetAlpha(lAlpha);
    pLabel->pCapTextOutline->SetAlpha(lAlpha);
    const float fY = strcmp(pLabel->pszKeyAction, "DropItem") == 0 ? p0[1] : p0[1] - 1.0f;
    V3 p1;
    zmath::vset(p1, p0[0], fY, 0.0f);
    pCap->Draw(pDrawBuffer, pCameraSpace, m0, p1);
    zmath::vset(p1, p0[0] + 4.0f, fY + 14.0f, 0.0f);
    pLabel->pCapText->Draw(pDrawBuffer, pCameraSpace, m0, p1);
    zmath::vset(p1, p0[0] + 5.0f, fY + 15.0f, 0.0f);
    pLabel->pCapTextOutline->Draw(pDrawBuffer, pCameraSpace, m0, p1);
    return true;
}

// Resolve the binding once for both the icon and the row's layout. A
// keyboard key called A must keep the PC key cap even with a pad attached.
struct SActionPrompt {
    SPortKeyLabel *label;
    const char *text;
    uint32 glyph;

    explicit SActionPrompt(ZActionMenuFade *menu, const char *entryPrompt = 0)
        : label(KeyLabel(menu)), text(entryPrompt ? entryPrompt : label->pszKeyAction ? InputPromptLabel(label->pszKeyAction)
                                                                                      : 0),
          glyph(InputKeyboardPrompts() ? 0 : PcPadLabelGlyph(text))
    {
    }

    bool UseIcon() const
    {
        return glyph || (!text && label->pszKeyAction && PcDataActive() && g_pGameData);
    }

    // The port draws its own icon or key name (PortDrawKeyLabel), rather
    // than the PC version's key cap or the scene's button picture.
    bool PortLabel() const
    {
        if (UseIcon())
            return true;
        if (!text || !*text)
            return false;
        return !(PortPcLayout() && InputKeyboardPrompts() && label->pCapText && label->pCapTextOutline);
    }
};

// The 360 uses a 10% title-safe inset at 1280x720. With a 32-unit
// button, the three centres are (144,82), (198,136) and (144,190).
// Work in HUD coordinates so UI scale still controls the buttons. Keep
// the group near the left edge on ultrawide displays. Key names take the
// same places as the pad's icons.
enum class ActionRow { Drop,
    Pickup,
    Action };

static SDL_FPoint ActionRowOffset(const SActionPrompt &prompt, ActionRow row, float x, float y)
{
    // At the PC's pixel size the rows keep the PC's places.
    if (!prompt.PortLabel() || GpuOriginalUiScale())
        return {};
    float width, height;
    PortPcHudResolution(&width, &height);
    const float unit = PortAutoHudLayout() ? 0.5f : 1.0f;
    const float left = SDL_min(width * 0.10f, 128.0f * unit);
    const float top = SDL_min(height * 0.10f, 72.0f * unit);
    const float cx = left + unit * (16.0f + (row == ActionRow::Pickup ? 54.0f : 0.0f));
    const float cy = top + unit * (10.0f + static_cast<int>(row) * 54.0f);
    return { cx - 9.0f - x, cy - 7.5f - y };
}

// Draws the key of the menu's action beside the button picture; false when the
// picture shows instead.
static bool PortDrawKeyLabel(ZActionMenuFade *pMenu, ZDrawBuffer *pDrawBuffer, ZCameraSpace *pCameraSpace, const float *m0,
    const float *p0, float *pfWidth, const SActionPrompt &prompt)
{
    SPortKeyLabel *pLabel = prompt.label;
    if (!pLabel->pszKeyAction || !pMenu->m_pButtonSymbol)
        return false;
    const char *pszKey = prompt.text;
    // The PC version's key cap.
    if (pszKey && *pszKey && PortDrawPcKeyCap(pMenu, pLabel, pszKey, pDrawBuffer, pCameraSpace, m0, p0)) {
        if (pfWidth)
            *pfWidth = -1.0f;
        return true;
    }
    // PC data: the PS2 button picture is the PC's blank key cap, so the pad
    // button's glyph from the font (pcpadglyphs.h) is drawn in its place.
    const bool bGlyph = prompt.UseIcon();
    char icon[5] = {};
    if (prompt.glyph) {
        UTC4ToUTF8(reinterpret_cast<unsigned char *>(icon), prompt.glyph);
        pszKey = icon;
    } else if (bGlyph) {
        pszKey = (g_pGameData->*OBM_PRIVATE(GameDataGetIcon))(pLabel->pszKeyAction, false);
    }
    if (!pszKey || !*pszKey)
        return false;
    if (!pLabel->pKeyText) {
        ZGROUP *pGroup = pMenu->m_pButtonSymbol->BaseGeom()->ParentGroup();
        if (!pGroup)
            return false;
        ZResourceManager *pResources = GetHM3GameData()->GetMenuElements()->GetXMLGUISystem()->GetResourceManager();
        V2 pos = { 5.0f, 5.0f };
        ZLINEOBJ *apObjects[2];
        for (int32 i = 0; i != 2; i++) {
            apObjects[i] = pResources->GetLineObj(pos, 0, 1, ZResourceManager::FT_MENU, ZResourceManager::ELEFT, false);
            if (!apObjects[i])
                return false;
            pGroup->AttachGeom(apObjects[i], true);
            apObjects[i]->SetAlignment(ZWINOBJ::ALIGNMENT_Top_Left);
        }
        pLabel->pKeyText = apObjects[0];
        pLabel->pKeyText->SetColor(0xffececec);
        pLabel->pKeyText->SetPriority(13);
        pLabel->pKeyTextOutline = apObjects[1];
        pLabel->pKeyTextOutline->SetColor(0);
        pLabel->pKeyTextOutline->SetPriority(12);
        pLabel->szKeyText[0] = 0;
    }
    if (strcmp(pLabel->szKeyText, pszKey) != 0) {
        strncpy(pLabel->szKeyText, pszKey, sizeof(pLabel->szKeyText) - 1);
        pLabel->szKeyText[sizeof(pLabel->szKeyText) - 1] = 0;
        pLabel->pKeyText->SetText(pLabel->szKeyText);
        pLabel->pKeyTextOutline->SetText(pLabel->szKeyText);
    }
    uint8 lAlpha = pMenu->m_pButtonSymbol->GetAlpha();
    // Give idle prompts a little more contrast over scenery (140 -> 171)
    // without changing the fully hidden or fully visible states.
    if (bGlyph)
        lAlpha = static_cast<uint8>(lAlpha + lAlpha * (255 - lAlpha) / (2 * 255));
    // The standalone action buttons have more room than inline text.
    const float size = bGlyph && !PortAutoHudLayout() && !GpuOriginalUiScale() ? 2.0f : 1.0f;
    V2 scale = { size, size };
    pLabel->pKeyText->SetScale(scale, false);
    pLabel->pKeyText->SetAlpha(lAlpha);
    pLabel->pKeyTextOutline->SetAlpha(lAlpha);
    if (bGlyph) {
        // The glyph (16 by 16, 13 above its baseline) instead of the cap, at the
        // cap's centre: the picture is 160 by 23 units, and the cap the 18 by 15 at
        // its top left.
        V3 p1;
        zmath::vset(p1, p0[0] + 9.0f - 8.0f * size, p0[1] + 7.5f + 5.0f * size, 0.0f);
        pLabel->pKeyText->Draw(pDrawBuffer, pCameraSpace, m0, p1);
        if (pfWidth)
            *pfWidth = 0.0f;
        return true;
    }
    // GetWidth is the wrap width; measure the text as FormatText does, in font
    // units scaled by the window system's background scale.
    ZWINDOWS *pSystem = static_cast<ZWINDOWS *>(ZGEOM::RefToPtr(CComRead(g_pEngineData->GetSceneCom(), "rWindows")));
    const float fScale = pSystem && pSystem->GetBgScale() > 0.0f ? pSystem->GetBgScale() : 1.0f;
    const float width = pLabel->pKeyText->GetStringWidth(pLabel->szKeyText, -1) / fScale;
    // The key name is centred where the icon would be (the cap's centre, 9
    // across), on the line the text beside it uses (the menu entries,
    // UpdateAllEntryPos, and the drop display's name, 12 below the picture's
    // top), so it sits in the middle of the button's place.
    const float left = p0[0] + 9.0f - width * 0.5f;
    V3 p1;
    zmath::vset(p1, left, p0[1] + 12.0f, 0.0f);
    pLabel->pKeyText->Draw(pDrawBuffer, pCameraSpace, m0, p1);
    zmath::vset(p1, left + 1.0f, p0[1] + 13.0f, 0.0f);
    pLabel->pKeyTextOutline->Draw(pDrawBuffer, pCameraSpace, m0, p1);
    // Its right edge from p0: a long name ("[SPACE]") moves the entries right.
    if (pfWidth)
        *pfWidth = 9.0f + width * 0.5f;
    return true;
}

// With a modern layout, whether the pickup row shows A rather than B, its own
// button: while B lets go of a body or human shield, or drags the body in the
// action list and A has nothing to do but pick up.
static bool PortPickupShowsInteract(ZActionMenuBase *pActions)
{
    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    if (pHitman && (pHitman->IsDragging() || pHitman->GetHumanShieldTarget()))
        return true;
    bool bDrag = false;
    for (uint32 i = 0; pActions && i < pActions->m_ActionEntrys.Count(); i++) {
        const int32 eType = static_cast<int32>(pActions->m_ActionEntrys[i].m_eActionType);
        if (eType == ZHM3ActionControl::eDragBody)
            bDrag = true;
        else if (eType != ZHM3ActionControl::eCancel && InputModernActionIsInteract(eType))
            return false;
    }
    return bDrag;
}

// The button of a menu's row with a modern layout, or 0 for the action's own.
static const char *PortRowPrompt(ZActionMenuBase *pMenu)
{
    const bool bEntryShown = !pMenu->m_bMenuOpen && pMenu->m_ActionEntrys.Count() >= 2;
    const int32 eType = bEntryShown ? static_cast<int32>(pMenu->m_ActionEntrys[0].m_eActionType) : -1;
    if (!pMenu->m_bActionMenuThis) {
        ZOSD *pOsd = GetHM3GameData() ? GetHM3GameData()->GetOSD() : 0;
        return InputModernEntryPrompt(eType, !pOsd || !PortPickupShowsInteract(pOsd->GetActionMenu()));
    }
    return bEntryShown ? InputModernEntryPrompt(eType) : 0;
}

// The button a menu's row shows, as PortDrawKeyLabel draws it: its picture, or
// its name when it has none. Copied: InputPromptLabel gives every caller the
// same text buffer.
static bool PortRowButton(ZActionMenuBase *pMenu, char *pszOut, size_t lSize)
{
    const SActionPrompt prompt(pMenu, PortRowPrompt(pMenu));
    const char *pszButton = prompt.text;
    char szIcon[5] = {};
    if (prompt.glyph) {
        UTC4ToUTF8(reinterpret_cast<unsigned char *>(szIcon), prompt.glyph);
        pszButton = szIcon;
    } else if (prompt.UseIcon())
        pszButton = (g_pGameData->*OBM_PRIVATE(GameDataGetIcon))(prompt.label->pszKeyAction, false);
    SDL_strlcpy(pszOut, pszButton ? pszButton : "", lSize);
    return *pszOut != 0;
}

// The action and pickup rows can be on one button (a modern layout while 47
// drags a body: PortPickupShowsInteract). With nothing to do there the button
// would show twice, and beside an entry it would show again without one: such a
// row is left out.
static bool PortRowRepeatsButton(ZActionMenuBase *pMenu)
{
    ZOSD *pOsd = GetHM3GameData() ? GetHM3GameData()->GetOSD() : 0;
    if (!pOsd || pMenu->m_ActionEntrys.Count() >= 2)
        return false;
    ZActionMenuBase *pAction = pOsd->GetActionMenu();
    ZActionMenuBase *pPickup = pOsd->GetPickupMenu();
    ZActionMenuBase *pOther = pMenu == pAction ? pPickup : (pMenu == pPickup ? pAction : 0);
    if (!pOther || pOther->m_bDisabled || !pOther->m_pButtonSymbol)
        return false;
    char szButton[32], szOther[32];
    if (!PortRowButton(pMenu, szButton, sizeof(szButton)) || !PortRowButton(pOther, szOther, sizeof(szOther)) ||
        SDL_strcmp(szButton, szOther) != 0)
        return false;
    return pMenu == pPickup || pOther->m_ActionEntrys.Count() >= 2;
}

// Port copy of ZActionMenuBase::Draw (src/hitman3/gui/ingamemenus.cpp, 0x003ad09c).
void ZActionMenuBase::Draw(ZDrawBuffer *pDrawBuffer, ZCameraSpace *pCameraSpace, const float *m0, const float *p0)
{
    if (m_bDisabled)
        return;
    // Port: one button for both rows shows once.
    if (PortRowRepeatsButton(this)) {
        m_bInitDraw = false;
        return;
    }
    M33 m1;
    V3 p1;
    mreset(m1);
    const SActionPrompt prompt(this, PortRowPrompt(this));
    const SDL_FPoint offset = ActionRowOffset(prompt, m_bActionMenuThis ? ActionRow::Action : ActionRow::Pickup, m_fXPos, m_fYPos);
    const float dx = offset.x, dy = offset.y;
    if (m_ActionEntrys.Count() >= 2) {
        for (auto it = m_ActionEntrys.begin(); it != m_ActionEntrys.end(); ++it) {
            const sActionEntry &entry = *it;
            zmath::vset(p1, entry.m_v3Position[0] + dx, entry.m_v3Position[1] + dy, 0.0f);
            entry.m_pText->Draw(pDrawBuffer, pCameraSpace, m0, p1);
            p1[0] += 1.0f;
            p1[1] += 1.0f;
            entry.m_pTextOutline->Draw(pDrawBuffer, pCameraSpace, m0, p1);
            if (!m_bMenuOpen)
                break;
        }
    }
    zmath::vset(p1, m_fXPos + dx, m_fYPos + dy, 0.0f);
    float fKeyWidth = 0.0f;
    if (m_pButtonSymbol && !PortDrawKeyLabel(this, pDrawBuffer, pCameraSpace, m1, p1, &fKeyWidth, prompt))
        m_pButtonSymbol->Draw(pDrawBuffer, pCameraSpace, m1, p1);
    // A key name wider than the picture ("[SPACE]") moves the entries right;
    // with the PC's key caps (width -1) they are 20 to the right, as the PC's
    // ConvertInputRefs sets (PC 0x668ad0).
    float fOffset = fKeyWidth < 0.0f ? 20.0f : (fKeyWidth > 26.0f ? fKeyWidth - 26.0f : 0.0f);
    if (fOffset != m_fAddActionMenuOffsetFromSymbol) {
        m_fAddActionMenuOffsetFromSymbol = fOffset;
        UpdateAllEntryPos();
    }
    if (m_ActionEntrys.Count() >= 2) {
        zmath::vset(p1, m_fXPos + dx + 32.0f + m_fAddActionMenuOffsetFromSymbol, m_fYPos + dy - 2.0f + m_lCurrentFocused * 16.0f, 0.0f);
        if (m_bMenuOpen)
            m_pFocusBar->Draw(pDrawBuffer, pCameraSpace, m1, p1);
        else if (m_ActionEntrys.Count() > 2)
            m_pMoreSymbol->Draw(pDrawBuffer, pCameraSpace, m1, p1);
        else
            m_pFocusBar->Draw(pDrawBuffer, pCameraSpace, m1, p1);
    }
    m_bInitDraw = false;
}

// Port copy of ZActionMenuBase::ConvertInputRefs (src/hitman3/gui/ingamemenus.cpp, 0x003ad3ec).
void ZActionMenuBase::ConvertInputRefs()
{
    m_pMoreSymbol = static_cast<ZWINPIC *>(ZGEOM::RefToPtr(m_rMoreSymbol));
    m_pFocusBar = static_cast<ZWINPIC *>(ZGEOM::RefToPtr(m_rFocusBar));
    m_pActiveLineObjectsGroup = static_cast<ZGROUP *>(ZGEOM::RefToPtr(m_rActiveLineObjectsGroup));
    m_pButtonSymbol = static_cast<ZWINPIC *>(ZGEOM::RefToPtr(m_rButtonSymbol));
    if (!m_pMoreSymbol || !m_pFocusBar || !m_pButtonSymbol)
        m_bDisabled = true;
    PortResetKeyLabel(this);
    PortSetPcCaps(this, m_rBigButtonSymbol_PcOnly, m_rButtonSymbolChar_PcOnly, m_rButtonSymbolChar_PcOnlyOutline, false);
}

// Port copy of ZActionMenu::Init (src/hitman3/gui/ingamemenus.cpp, 0x003adc34).
void ZActionMenu::Init()
{
    ZActionMenuBase::Init();
    m_bForceCloseContainerMenu = false;
    m_bActionMenuThis = true;
    m_pDisplayedContainerAction = 0;
    PortSetKeyAction(this, "ActionMenuOpen");
}

// Port copy of ZPickupMenu::Init (src/hitman3/gui/ingamemenus.cpp, 0x003afc98).
void ZPickupMenu::Init()
{
    ZActionMenuBase::Init();
    m_bActionMenuThis = false;
    PortSetKeyAction(this, "PickupMenuOpen");
}

// Port copy of ZDropDisplay::Init (src/hitman3/gui/ingamemenus.cpp, 0x003b0790).
void ZDropDisplay::Init()
{
    ZActionMenuFade::Init();
    m_pBaseGeom->Hide(true);
    m_bDragging = false;
    m_bMenuOpen = false;
    m_fVisibility = 1.0f;
    m_pOldRHandItem = 0;
    m_pOldLHandItem = 0;
    m_fAddActionMenuOffsetFromSymbol = 0.0f;
    m_bInitsDone = false;
    m_bDisplayingDrop = false;
    PortSetKeyAction(this, "DropItem");
}

// Port copy of ZDropDisplay::Draw (src/hitman3/gui/ingamemenus.cpp, 0x003b0cdc).
void ZDropDisplay::Draw(ZDrawBuffer *pDrawBuffer, ZCameraSpace *pCameraSpace, const float *m0, const float *p0)
{
    if (!m_bDisabled) {
        M33 m1;
        mreset(m1);
        const SActionPrompt prompt(this);
        const SDL_FPoint offset = ActionRowOffset(prompt, ActionRow::Drop, m_pButtonPos[0], m_pButtonPos[1]);
        if (m_bDisplayingDrop) {
            // Port: with the PC's key cap the bar and the name are 20 to the
            // right (ZDropDisplay::Init2 PC 0x66a3e0, m_fAddActionMenuOffsetFromSymbol 20).
            const float fCapOffset = PortPcCapShown(this) ? 20.0f : 0.0f;
            V3 pBar;
            V3 pText;
            zmath::vset(pBar, m_pFocusBarPos[0] + fCapOffset + offset.x, m_pFocusBarPos[1] + offset.y, m_pFocusBarPos[2]);
            zmath::vset(pText, m_pTextPos[0] + fCapOffset + offset.x, m_pTextPos[1] + offset.y, m_pTextPos[2]);
            m_pFocusBar->Draw(pDrawBuffer, pCameraSpace, m1, pBar);
            m_pText->Draw(pDrawBuffer, pCameraSpace, m1, pText);
            V3 p1;
            zmath::vset(p1, pText[0] + 1.0f, pText[1] + 1.0f);
            m_pTextOutline->Draw(pDrawBuffer, pCameraSpace, m1, p1);
        }
        V3 button;
        zmath::vset(button, m_pButtonPos[0] + offset.x, m_pButtonPos[1] + offset.y, m_pButtonPos[2]);
        if (m_pButtonSymbol && !PortDrawKeyLabel(this, pDrawBuffer, pCameraSpace, m1, button, 0, prompt))
            m_pButtonSymbol->Draw(pDrawBuffer, pCameraSpace, m1, m_pButtonPos);
    }
}

// Port copy of ZDropDisplay::ConvertInputRefs (src/hitman3/gui/ingamemenus.cpp, 0x003b0de8).
void ZDropDisplay::ConvertInputRefs()
{
    m_pFocusBar = static_cast<ZWINPIC *>(ZGEOM::RefToPtr(m_rFocusBar));
    m_pButtonSymbol = static_cast<ZWINPIC *>(ZGEOM::RefToPtr(m_rButtonSymbol));
    m_pText = static_cast<ZCHAROBJ *>(ZGEOM::RefToPtr(m_rText));
    m_pText->SetPriority(13);
    m_pText->SetColor(0xffececec);
    m_pTextOutline = static_cast<ZCHAROBJ *>(ZGEOM::RefToPtr(m_rTextOutline));
    m_pTextOutline->SetPriority(12);
    m_pTextOutline->SetColor(0);
    m_pText->SetAlignment(ZWINOBJ::ALIGNMENT_Top_Right);
    m_pTextOutline->SetAlignment(ZWINOBJ::ALIGNMENT_Top_Right);
    PortResetKeyLabel(this);
    PortSetPcCaps(this, m_rBigButtonSymbol_PcOnly, m_rButtonSymbolChar_PcOnly, m_rButtonSymbolChar_PcOnlyOutline, true);
}
