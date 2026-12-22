// The scene change's port behaviour: a game Quick Play started ends in the
// launcher. Kept out of the game source (port/overrides.json,
// docs/development/port/overrides.md).
#include "engine/enginedata/scene.h"
#include "engine/mods/_sdl/modfront.h"
#include "engine/system/sysinterface.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include <SDL3/SDL.h>

// The scene's name without its folders and extension is pszBase.
static bool SceneIs(const char *pszScene, const char *pszBase)
{
    const char *pszName = pszScene;
    for (const char *p = pszScene; *p; p++) {
        if (*p == '/' || *p == '\\')
            pszName = p + 1;
    }
    const size_t lLength = SDL_strlen(pszBase);
    return SDL_strncasecmp(pszName, pszBase, lLength) == 0 && (pszName[lLength] == 0 || pszName[lLength] == '.');
}

// Port copy of 0x0014e3b0: ZScene::Load (92 bytes) (src/engine/enginedata/scene.cpp)
void ZScene::Load(const char *scene_name)
{
    // Port: Quick Play's mission has no career to save or main menu to go
    // back to. After the newspaper (saveandcontinue, the career manager) and
    // from the pause menu's Quit (HitmanBloodMoney, the front end) it goes back
    // to the launcher's screen it was started from.
    if (LauncherQuickPlaySession() && g_pSysInterface &&
        ((SceneIs(scene_name, "OBM_News") && !ModFrontNewspaper()) || SceneIs(scene_name, "saveandcontinue") || SceneIs(scene_name, "HitmanBloodMoney"))) {
        SDL_Log("quick play: %s goes back to the launcher", scene_name);
        // The menus unload the scene before they name the next one.
        m_Changing = false;
        g_pSysInterface->m_bQuit = true;
        LauncherRequestReturn();
        return;
    }
    m_Changing = true;
    char *t = m_SceneName;
    while (*scene_name) {
        if (*scene_name == '/')
            *t = '\\';
        else
            *t = *scene_name;
        scene_name++;
        t++;
    }
    *t = 0;
}
