// The PC version's HUD and menu layout setting (pc_layout; pclayoutsdl.h).
#include "hitman3/gui/_sdl/pclayoutsdl.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/disc.h"

// Automatic (the default) uses the PC layout while the PC installation's data
// is played: its HUD frame has the bar slots at the PC's places and its fonts are
// wider than the disc's, which the PC's spacing was made for. With the disc the
// PS2 layout fits the PS2 textures and fonts (docs/guide/enhancements.md).
bool PortPcLayout()
{
    const int32 lLayout = Settings().lPcLayout;
    if (lLayout == PC_LAYOUT_AUTO)
        return PcDataActive();
    return lLayout == PC_LAYOUT_ON;
}

// The Xbox 360 ISO is played as a PC installation, but its HUD textures come
// from the 360 scenes (xboxscene.cpp), whose health frame is the PS2's.
bool PortPcHealthFrame()
{
    return PcDataActive() && !DiscIsXbox360();
}
