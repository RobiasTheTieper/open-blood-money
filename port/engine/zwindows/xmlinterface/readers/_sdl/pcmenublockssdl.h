#ifndef OPENBLOOD_PORT_ENGINE_ZWINDOWS_XMLINTERFACE_READERS__SDL_PCMENUBLOCKSSDL_H
#define OPENBLOOD_PORT_ENGINE_ZWINDOWS_XMLINTERFACE_READERS__SDL_PCMENUBLOCKSSDL_H

#include "openblood/engine_types.h"

// The PC version's menu entries the port shows: the disc's menu XML keeps the
// PC blocks (<Platform PC="True">) that the PS2 reader skips. The port takes
// the ones for the keyboard configuration and Exit Game, and adds Exit Game
// to the main menu as the PC menus have it.

// Before parsing: finds the PC blocks to take, and returns the text to parse
// (pBuffer, or a copy with the main menu's Exit Game added; *piSize updated).
char *PortPcMenuPrepare(char *pBuffer, int32 *piSize);
// After parsing: frees the copy PortPcMenuPrepare made.
void PortPcMenuFinish(char *pParsed, char *pBuffer);
// At each <Platform> start, in document order: >0 to force-include the block,
// <0 to force-exclude it, 0 to follow the default platform rules.
int32 PortPcMenuBlock();
// At an element start the PS2 rules exclude: true to include it anyway (a PC
// template the taken blocks use, and everything inside it).
bool PortPcMenuElementStart(const char *pszName, const char *pszNameAttribute);
// At the matching element end: true if that element was included this way.
bool PortPcMenuElementEnd();
// True when premiss.xml's weapon screens, and postmiss.xml's results, took the Xbox
// 360's own layout, on the same page as its briefing (PortPcMenuXenonBriefing).
bool PortPcMenuXenonPremiss();
bool PortPcMenuXenonPostmiss();
// True when premiss.xml's screens took the PC version's 640x480 layout (the PC
// installation's data).
bool PortPcMenuPremissLayout();
// True when the menus took the PC version's own windows, larger than the PS2's
// 512 x 448 page: the PC installation's data with the menus at the PC's pixel
// size (GpuOriginalUiScale). A UI scale changed in play keeps the windows read.
bool PortPcMenuOriginalLayout();
// True when the briefing took the Xbox 360's own layout, a page of 640 x 360 menu
// units (the disc's 1280 x 720 pixels).
bool PortPcMenuXenonBriefing();

#endif
