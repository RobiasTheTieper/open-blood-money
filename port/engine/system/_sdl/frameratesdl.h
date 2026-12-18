#ifndef OPENBLOOD_PORT_FRAMERATESDL_H
#define OPENBLOOD_PORT_FRAMERATESDL_H

#include "openblood/frameclock.h"
#include "openblood/framedelta.h"

// The configured 30 fps mode keeps the original physics scheduling.
// Motion and decay in framedelta.h always use the measured unscaled dt.
bool PS2FrameRate();

// A 1/60 s field is half of a reference frame (used by the map).
float PS2FieldFraction();

#endif
