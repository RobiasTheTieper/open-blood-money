#ifndef OPENBLOOD_PORT_ENGINE_MODS__SDL_MODANIMATIONS_H
#define OPENBLOOD_PORT_ENGINE_MODS__SDL_MODANIMATIONS_H

// The animations of mods (animations/*.anm) in the scene's animation set. They
// take places behind the scene's own headers, so the engine plays, blends and
// saves them like the game's (docs/internals/formats/anm.md, "Animations of
// mods"). A place follows from the animation's name, so that a saved game finds
// the same one after other mods come or go.

#include "openblood/engine_types.h"

namespace Animation {
struct ActiveAnimation;
struct Header;
struct Manager;
}

// Animation::Manager::LoadDataBlock (port/patches/game/engine-animation.patch):
// the header array for a scene with lCount animations, and once the scene's are
// in it, the mods' behind them.
Animation::Header *ModAnimationsAllocate(int32 lCount);
void ModAnimationsLoad(Animation::Manager *pManager, Animation::Header *pHeaders);
// Animation::ActiveAnimation::LoadSave: a saved game may name an animation that
// is shorter now or gone.
void ModAnimationsRestored(Animation::ActiveAnimation *pActive);

// Reads the files again. What plays goes on with the new version.
void ModAnimationsRefresh();
// ... when one of them changed (obm.debug.watch_files).
void ModAnimationsWatch();

// "animations/knock.anm", or "animations/office.anm#knock" for one of several
// in a file. 0 when no active mod has it.
Animation::Header *ModAnimationFind(const char *pszName);
void ModAnimationsVisit(void (*pVisit)(void *, const char *pszName), void *pUser);

#endif
