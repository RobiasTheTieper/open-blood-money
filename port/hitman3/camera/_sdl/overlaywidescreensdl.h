#ifndef OPENBLOOD_PORT_HITMAN3_CAMERA__SDL_OVERLAYWIDESCREENSDL_H
#define OPENBLOOD_PORT_HITMAN3_CAMERA__SDL_OVERLAYWIDESCREENSDL_H

class ZBaseGeom;
class ZCAMERA;

// True for the overlay camera (ZHM3OverlayCameraClass) while it shows a mask
// that covers the whole 4:3 picture: the binoculars, a keyhole, a closet's slats
// or a scope without the centre camera. In widescreen the view clears the
// picture's sides black before such a mask is drawn (overlaywidescreensdl.cpp).
bool PortOverlayCoversPicture(ZCAMERA *pCamera);
// True for the overlay camera (ZHM3OverlayCameraClass): its masks and the
// picture-in-picture border are drawn slightly larger than the picture
// (zoldviewsdl.cpp, UpdateMatrices).
bool PortIsOverlayCamera(const ZCAMERA *pCamera);
// How much larger than in 4:3 the front end's HITMAN logo (CMainMenu's overlay and
// logo cameras) is drawn, about the picture's centre (zoldviewsdl.cpp,
// UpdateMatrices). In a wide picture the Xbox 360 fits it to the width, so it is 4/3
// as large at 16:9. The scene itself shows more at the sides there, as the port's
// does. 1 for every other camera.
float PortMenuSceneZoom(const ZCAMERA *pCamera);
// The same for the dark edges over that scene, a mesh made for 4:3 (StripsUniforms).
// They reach the sides of a picture wider than 16:9 too. False for every other mesh.
bool PortMenuSceneEdgesZoom(ZBaseGeom *pBaseGeom, float *pZoomX, float *pZoomY);

#endif
