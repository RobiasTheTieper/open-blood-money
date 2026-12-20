// The training level's port behaviour: the disc keeps the PC version's tutorials, which
// name keys; they show while the keyboard and mouse are in use.
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "engine/zstdlib/zhash.h"
#include "hitman3/levelcontrol/levelcontrolm00.h"
#include "hitman3/hitman3/hm3properties.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "hitman3/characters/hm3actor.h"
#include "hitman3/characters/hm3items.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/geomsextend/zfactoryproducer.h"
#include "engine/enginedata/locale.h"
#include "engine/system/sysinput.h"
#include "hitman3/gui/osd.h"
#include "hitman3/gui/gui.h"
#include "engine/globals/globals.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>
#include "engine/zstdlib/zscriptc_messages.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "engine/system/_sdl/portoverride.h"

// The copied game code below switches on enums without every value, as the game does.
#pragma GCC diagnostic ignored "-Wswitch"

// Some controller tutorials mix {circle} style tokens with literal PS2
// button names. Use the actual binding for the latter too. The Xbox text
// assumes a different layout (for example LT for sneak instead of LB).
static void TutorialPadLabels(zstring &text, const char *source)
{
    static const struct {
        const char *literal;
        const char *button;
    } names[] = {
        { "L1", "left1" }, { "L2", "left2" }, { "L3", "leftstick" },
        { "R1", "right1" }, { "R2", "right2" }, { "R3", "rightstick" },
        { "SELECT", "select" }, { "START", "start" }
    };
    const char *start = source;
    for (const char *p = source; *p;) {
        if (*p == '{') {
            const char *end = strchr(p, '}');
            if (!end)
                break;
            p = end + 1;
            continue;
        }
        if (*p < 'A' || *p > 'Z' || (p != source && SDL_isalnum(static_cast<unsigned char>(p[-1])))) {
            ++p;
            continue;
        }
        const char *word = p;
        while (SDL_isalnum(static_cast<unsigned char>(*p)))
            ++p;
        for (const auto &name : names) {
            if (static_cast<size_t>(p - word) != strlen(name.literal) || strncmp(word, name.literal, p - word))
                continue;
            if (const char *label = InputPromptPadLabel(name.button)) {
                text.append(start, word, std::forward_iterator_tag());
                text += label;
                start = p;
            }
            break;
        }
    }
    text += start;
}

// Port copy of ZHM3LevelControlM00::GetLocalisedText (src/hitman3/levelcontrol/levelcontrolm00.cpp, 0x003e52d0).
void ZHM3LevelControlM00::GetLocalisedText(zstring &sDest, const char *szLocalePath)
{
    char szBfr[256];
    // The disc keeps the PC version's tutorials, which name keys.
    const char *szPlatform = InputKeyboardPrompts() ? "_PC" : "_PS2";
    // Port: the game passes szPlatform as well, which the format does not use.
    sprintf(szBfr, "M00/Tutorials/%s", szLocalePath);
    const char *szLocaleString = g_pEngineData->m_pLocaleResources->GetResourceText(szBfr);
    strcat(szBfr, szPlatform);
    if (g_pEngineData->m_pLocaleResources->HasResource(szBfr)) {
        szLocaleString = g_pEngineData->m_pLocaleResources->GetResourceText(szBfr);
    }
    zstring labels;
    if (szLocaleString && !InputKeyboardPrompts()) {
        TutorialPadLabels(labels, szLocaleString);
        szLocaleString = labels.c_str();
    }
    GetHM3GameData()->InsertIconsInText(sDest, szLocaleString, true);
}
