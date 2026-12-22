// The game's price list (port/overrides.json, docs/development/port/overrides.md).
#include "engine/system/sysfile.h"
#include "common/basic/zfilepath.h"
#include "hitman3/levelcontrol/money.h"
#include "hitman3/hitman3/hm3gamedata.h"
#include "engine/mods/_sdl/modfront.h"

// Port copy of 0x00405834: ZMoneySystem::LoadSettings (112 bytes) (src/hitman3/levelcontrol/money.cpp)
void ZMoneySystem::LoadSettings()
{
    ZMoneySystemXMLReader XMLReader(&m_sPrices);
    ZFilePath FilePath;
    FilePath.Clear();
    FilePath.Append("Money.xml");
    XMLReader.XMLParse(FilePath.AsChar());
    // Port: the list pays by the names of the campaign's missions, and a
    // standalone level has another (launcherstate.cpp, SetCustomLevelRow).
    const int32 lLevel = GetHM3GameData()->GetLevelLinking()->LevelNameToNum("OBM");
    for (int32 i = 0; lLevel >= 0 && i < 6; i++)
        m_sPrices.iObjectivePrices[lLevel][i] = ModFrontReward(i + 1);
}
