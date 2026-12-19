#ifndef OPENBLOOD_PORT_HITMAN3_GUI__SDL_PCLAYOUTSDL_H
#define OPENBLOOD_PORT_HITMAN3_GUI__SDL_PCLAYOUTSDL_H

// The PC version's HUD and menu layout (pc_layout; docs/guide/enhancements.md#pc-hud-and-menu-layout,
// docs/development/pc-differences/gui-and-input.md). The game functions that place
// the weapon display, the health and disguise bars, the container menu, the briefing
// screens and the inventory description are replaced in port/ (hudlayoutoverridesdl.cpp,
// menulayoutoverridesdl.cpp, slideroverridesdl.cpp); each uses the PC's numbers
// while this is true and the PS2's otherwise.
bool PortPcLayout();
// Whether the health frame is the PC scenes', whose bar slots are at x 61 and 86
// and 8 wide. The disc's frame and the Xbox 360 scenes' have them at the PS2's
// places, 51 and 75, 6 wide. The bars follow the frame whatever the layout.
bool PortPcHealthFrame();
// The disguise and health bars' width: 8 in the PC scenes' frame, 6 in the
// others (hudlayoutoverridesdl.cpp).
float PortOsdBarWidth();

#endif
