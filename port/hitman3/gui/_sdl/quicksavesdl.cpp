// Quick save and quick load (always enabled; bind keys under Settings -> Buttons).
// A quick save bypasses the difficulty's save limit and is stored inside the
// active profile's <profilename>.obmprofile.json (under "quicksave"), so it
// never overwrites one of the three pause-menu save slots.

#include "hitman3/gui/_sdl/quicksavesdl.h"
#include "hitman3/gui/_sdl/savesdl.h"
#include "hitman3/gui/saveps2.h"
#include "hitman3/gui/gui.h"
#include "hitman3/gui/osd.h"
#include "hitman3/gui/hm3savebase.h"
#include "hitman3/gui/menu/system/hm3menuelements.h"
#include "hitman3/characters/zhitman3.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/debug/_sdl/debugui.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/locale.h"
#include "engine/serializerlib/streambase.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "engine/system/sysinterface.h"
#include "engine/zstdlib/zstring.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>

#ifndef OPENBLOOD_PLACEMENT_NEW
#define OPENBLOOD_PLACEMENT_NEW
inline void *operator new(size_t, void *pAddress) throw() { return pAddress; }
#endif

extern ZEngineDataBase *g_pEngineData;

enum {
    QUICK_SAVE_CONTROL_SIZE = 0x6400,
    QUICK_SAVE_DATA_SIZE = 0xa8400,
    QUICK_TEXT_MAX = 256
};

class ZQuickSaveBufferStream : public IOutputStream {
public:
    ZQuickSaveBufferStream()
        : m_pData(0), m_lSize(0), m_lCap(0), m_bError(false)
    {
    }
    virtual ~ZQuickSaveBufferStream()
    {
        SDL_free(m_pData);
    }
    virtual void Write(const void *pData, const size_t lSize)
    {
        if (m_bError || !lSize)
            return;
        if (m_lSize + lSize > m_lCap) {
            size_t lNext = m_lCap ? m_lCap * 2 : 32768;
            while (lNext < m_lSize + lSize)
                lNext *= 2;
            uint8 *pNew = static_cast<uint8 *>(SDL_realloc(m_pData, lNext));
            if (!pNew) {
                m_bError = true;
                return;
            }
            m_pData = pNew;
            m_lCap = lNext;
        }
        SDL_memcpy(m_pData + m_lSize, pData, lSize);
        m_lSize += lSize;
    }
    const uint8 *Data() const { return m_pData; }
    size_t Size() const { return m_lSize; }
    bool Error() const { return m_bError; }

private:
    uint8 *m_pData;
    size_t m_lSize;
    size_t m_lCap;
    bool m_bError;
};

// Standard C++ protected-member accessor so quick load can suppress
// ZHM3GameData::PreFrameUpdate's "LoadSuccessMenu" popup without modifying src/.
struct ZGameDataQuickLoadAccess : public ZGameData {
    static void ClearJustLoaded(ZGameData *pData)
    {
        pData->*(&ZGameDataQuickLoadAccess::m_bGameJustLoaded) = false;
    }
};

static char s_aLoadGameInfo[sizeof(ZLoadGameInfoPS2)];
static bool s_bSaveKeyDown;
static bool s_bLoadKeyDown;
static bool s_bHasQuickSave;
// Cleared on the first frame after a quick load's NukeAndRestart so the modal
// "Game Loaded" popup (LoadSuccessMenu) does not pause gameplay.
static bool s_bSuppressNextLoadPopup;
// A mod's request (QuickSaveRequest): 0 none, 1 save, 2 load.
static int32 s_lRequest;

static void ShowMessage(const char *pszText)
{
    ZOSD *pOSD = GetHM3GameData()->GetOSD();
    if (pOSD)
        pOSD->AddHint(pszText, false, false, OSDELEM_ALL, false, 0);
}

// Gameplay in a mission, as the pause menu's save allows it: not in the hideout
// or the final mission, with no menu, map, movie or cut sequence over it.
static bool CanQuickSave()
{
    if (!g_pEngineData || !g_pGameData || !g_pGameData->GetMenuElements())
        return false;
    ZHitman3 *pHitman = GetHM3GameData()->GetHitman();
    if (!pHitman || pHitman->IsDead() || pHitman->IsInCutsequence() || g_pSysInterface->m_bMoviePlaying)
        return false;
    ZXMLGUISystem *pXMLGUISystem = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    if (pXMLGUISystem && pXMLGUISystem->GetNumOfWindows() > 0)
        return false;
    ZGui *pGUI = GetHM3GameData()->GetGUI();
    if (pGUI && pGUI->IsMapOpen())
        return false;
    const char *pszScene = g_pEngineData->GetSceneName();
    if (pszScene && stristr(pszScene, "HideOut"))
        return false;
    const char *pszLevel = GetHM3GameData()->GetLevelLinking()->GetCurrentLevelName();
    return !pszLevel || strcmp(pszLevel, "M13") != 0;
}

static void QuickSave()
{
    ZLevelLinking *pLevelLinking = GetHM3GameData()->GetLevelLinking();
    ZQuickSaveBufferStream Control;
    ZQuickSaveBufferStream Data;
    g_pEngineData->SaveGame(Control, Data);
    const bool bFits = !Control.Error() && !Data.Error() &&
        Control.Size() <= static_cast<size_t>(QUICK_SAVE_CONTROL_SIZE) + 0x100 &&
        Data.Size() <= static_cast<size_t>(QUICK_SAVE_DATA_SIZE) + 0x1000;
    const bool bSaved = bFits &&
        SaveQuickSaveWrite(Control.Data(), Control.Size(), Data.Data(), Data.Size(), pLevelLinking->GetCurrentLevelNum(),
            pLevelLinking->GetCurrentLevelName());
    s_bHasQuickSave = s_bHasQuickSave || bSaved;
    SDL_Log("quick save: %s", bSaved ? "saved" : "failed");
    ShowMessage(bSaved ? "AllLevels/Interface/SaveLoad/ProgressSaved" : "AllLevels/Interface/SaveLoad/SaveFailed");
}

static bool QuickLoad()
{
    char szControlUri[128];
    char szDataUri[128];
    if (!SaveQuickSaveLoad(szControlUri, sizeof(szControlUri), szDataUri, sizeof(szDataUri)))
        return false;
    IHM3SaveInterface *pSaveInterface = static_cast<ZHM3MenuElements *>(g_pGameData->GetMenuElements())->GetSaveInterface();
    if (pSaveInterface)
        pSaveInterface->KeepSave();
    ZLoadGameInfoPS2 *pInfo = new (s_aLoadGameInfo) ZLoadGameInfoPS2;
    pInfo->SetFilenames(szControlUri, szDataUri);
    SDL_Log("quick load");
    s_bSuppressNextLoadPopup = true;
    g_pEngineData->LoadGame();
    return true;
}

static bool ActionKeyPressed(int32 lAction, bool *pbWasDown)
{
    const bool bDown = InputActionHeld(lAction);
    const bool bPressed = bDown && !*pbWasDown;
    *pbWasDown = bDown;
    return bPressed;
}

void QuickSaveRequest(bool bLoad)
{
    s_lRequest = bLoad ? 2 : 1;
}

bool QuickSaveAllowed()
{
    return CanQuickSave();
}

bool QuickSaveFrame()
{
    if (s_bSuppressNextLoadPopup && g_pGameData) {
        ZGameDataQuickLoadAccess::ClearJustLoaded(g_pGameData);
        s_bSuppressNextLoadPopup = false;
    }
    const int32 lRequest = s_lRequest;
    s_lRequest = 0;
    bool bSave = ActionKeyPressed(INPUT_ACTION_QUICK_SAVE, &s_bSaveKeyDown) || lRequest == 1;
    bool bLoad = ActionKeyPressed(INPUT_ACTION_QUICK_LOAD, &s_bLoadKeyDown) || lRequest == 2;
    if (!(bSave || bLoad) || !CanQuickSave())
        return false;
    if (bSave) {
        QuickSave();
        return false;
    }
    return QuickLoad();
}
