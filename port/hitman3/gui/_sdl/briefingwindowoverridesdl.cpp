// The first window of the briefing (port/overrides.json,
// docs/development/port/overrides.md): the way back from a standalone level's.
#include "engine/audio/soundengine/sound.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/mods/_sdl/modfront.h"
#include "engine/system/sysinterface.h"
#include "hitman3/gui/menu/windows/briefingstandalone.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"

// Port copy of 0x003d8d2c: ZBriefingStandalone::CloseWindow (136 bytes) (src/hitman3/gui/menu/windows/briefingstandalone.cpp)
void ZBriefingStandalone::CloseWindow(ZResourceManager *pResourceManager, bool bPopWindow)
{
    if (bPopWindow)
        GetHM3GameData()->GetBriefingControl()->StopSpeech();
    ZStandardWindow::CloseWindow(pResourceManager, bPopWindow);
    if (g_pSysInterface->m_pSoundDll)
        g_pSysInterface->m_pSoundDll->Pause(true, false);
    // Port: only a standalone level's window closes without another scene, and
    // then it goes where the pause menu's Quit goes.
    if (bPopWindow && ModFrontUses(MOD_FRONT_BRIEFING))
        g_pEngineData->LoadScene("HitmanBloodMoney");
}
