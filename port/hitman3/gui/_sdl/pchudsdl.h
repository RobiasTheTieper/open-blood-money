#ifndef OPENBLOOD_PORT_HITMAN3_GUI__SDL_PCHUDSDL_H
#define OPENBLOOD_PORT_HITMAN3_GUI__SDL_PCHUDSDL_H

#include "openblood/engine_types.h"

class ZCAMERA;

// The PC version's HUD size (pc_hud_size; docs/guide/enhancements.md#pc-hud-size).
// The PC draws ZOSD's HUD in window pixels: its element positions come from the
// window's width and height (ZOSD::InitElementPositions, PC 0x660c00) and a
// texture or font pixel is one window pixel, so at 1024 x 768 the HUD is half the
// size the PS2's 512 x 448 picture gives it. With the setting the port lays the
// HUD out the same way: ZOSD places its elements in a "screen" as many units wide
// and high as the HUD area has window pixels (PortPcHudResolution), and the HUD
// camera's projection is scaled so that one unit is one window pixel
// (PortPcHudCameraScale, applied in ZCameraViewEntrySDL::UpdateMatrices).

// Desktop fits the HUD and menus to the picture, rather than drawing them at the
// PC's pixel size (GpuOriginalUiScale).
bool PortAutoHudLayout();
// The HUD and menus are drawn at the PC's pixel size: the Original UI scale, which
// does nothing with pc_hud_size off.
bool PortPcPixelSize();
// True while the HUD uses the PC positioning code.
bool PortPcHudSize();
// The size ZOSD places its elements in: the HUD area in window pixels with the
// setting, the game's 512 x 448 without it.
void PortPcHudResolution(float *pfWidth, float *pfHeight);
// A position in the game's logical screen (512 x 448, the main camera's
// viewport, the security camera's overlay) in the HUD's units.
void PortPcHudFromLogical(float *pfX, float *pfY);
// ZOSD::InitElementPositions placed the elements for this size.
void PortPcHudPlaced(float fWidth, float fHeight);
// True when the HUD's size is no longer the one the elements were placed for;
// gives the old size and records the new.
bool PortPcHudPlacedFor(float fWidth, float fHeight, float *pfOldWidth, float *pfOldHeight);
// The HUD camera (ZOSD's OsdCamera), registered by ZOSD every frame.
void PortPcHudSetCamera(const ZCAMERA *pCamera);
// The HUD camera's safe origin and logical pixels per HUD unit. Applies to
// the original HUD too when it would otherwise extend under a cutout.
bool PortPcHudCameraScale(const ZCAMERA *pCamera, float *pfLeft, float *pfTop, float *pfScaleX, float *pfScaleY);
// For the XML menu cameras (MenuCam, DialogCam, TRCCam, and BackgroundCam
// under a 2D background) with pc_hud_size on: the logical-to-window-pixel
// scale so 2D menus draw at 1:1 PC pixel size centred in the picture instead
// of stretched across the whole window. Skipped while the top window shows 3D
// items (the inventory and the weapon and upgrade screens). All layouts are
// additionally constrained to the safe area.
bool PortPcMenuCameraScale(const ZCAMERA *pCamera, float *pfScaleX, float *pfScaleY);
// A 3D scene is behind the menus. Their background camera then keeps the units of
// the 512 x 448 screen, whatever the page's size and scale.
bool PortMenuBackgroundIsScreen();
// The PC weapon screens use a 640x480 page even when the other menus use
// the PS2 layout. Clip to that page after fitting it to the picture.
bool PortPcMenuIsWeaponPage(const ZCAMERA *pCamera);
void PortPcWeaponPageScissor(const uint32 *pViewport, int32 *pScissor);
// How much larger than the 512x448 logical screen the camera's window is before
// it is scaled, about the centre: the PC version's own windows
// (PortPcMenuOriginalLayout), and 1 for the others.
void PortPcMenuPageGrow(const ZCAMERA *pCamera, float *pfGrowX, float *pfGrowY);
// The dimmer a dialog puts over the layer under it (ZXMLGUISystem::AddOverlayFrame)
// is the size of the window under it. For that layer's camera, stretch it over
// the whole picture, wide windows and the menu scale included, and return true
// so the camera's view is not clipped to the 512x448 screen.
bool PortMenuOverlayCover(const ZCAMERA *pCamera);
// The credits' curtain covers the picture whatever the menu scale is
// (ZFadeGraphic::Update, textcreditsoverridesdl.cpp), and the background camera
// blacks out the level behind M13's end credits. Neither camera may be clipped
// to the 512x448 screen while a credits window is open.
bool PortMenuCreditsBackdrop(const ZCAMERA *pCamera);
// The inventory's panel at the PC version's pixel size (GpuOriginalUiScale), kept at
// the bottom of the picture: the scale about the screen's centre of the cameras that
// draw it, and how far down it then moves, in logical pixels. The items above it
// have their own camera, which looks lower the more lines the picture has; those
// are left alone at the other scales (ZHM3InventoryMenu::UpdateItemView).
bool PortPcInventoryCameraTransform(const ZCAMERA *pCamera, float *pfScaleX, float *pfScaleY, float *pfOffsetY);
void PortPcInventoryLines(float *pfLines);
// The frame around the map and the map geometry use separate cameras.
bool PortMapCameraTransform(const ZCAMERA *camera, float *scaleX, float *scaleY, float *offsetY);
bool PortMapCameraScissor(const ZCAMERA *camera, int *left, int *right);
// The scale PortPcMenuCameraScale gives the menus' camera (MenuCam) now, for a
// menu element that places itself in window pixels (the credits). False while
// the menus are drawn at the game's size.
bool PortPcMenuScale(float *pfScaleX, float *pfScaleY);

#endif
