#ifndef OPENBLOOD_PORT_ENGINE_MODS__SDL_MODANIMFILE_H
#define OPENBLOOD_PORT_ENGINE_MODS__SDL_MODANIMFILE_H

// A mod's animation file (animations/*.anm): the game's ANM container with a
// database of its own (docs/internals/formats/anm.md, "Animations of mods").
// Written by tools/port/scene/anim_file.py. No globals and no SDL.

#include "openblood/engine_types.h"
#include <stddef.h>

enum EModAnimStream {
    MOD_ANIM_STATE,
    MOD_ANIM_BONES,
    MOD_ANIM_GROUND,
    MOD_ANIM_POSE,
    MOD_ANIM_STREAMS
};

enum {
    // The highest ids a model's lookups hold. No scene uses them, so a channel
    // renamed to one plays nowhere.
    MOD_ANIM_NO_BONE = 1021,
    MOD_ANIM_NO_POSE = 125,
    MOD_ANIM_MAX_NAME = 64
};

struct SModAnimClip {
    const char *pszName;
    int32 lFrames;
    int32 lStates;              // body parts, bits of Animation::Header::m_States
    bool bUpperBody;
    float fBlendFrames;
    float vCycle[3];            // how far the root motion goes
    bool bMoves;                // the root motion is more than a constant
    const uint8 *apStreams[MOD_ANIM_STREAMS];   // 0 where it has none
    uint32 alSizes[MOD_ANIM_STREAMS];
};

struct SModAnimFile {
    const uint8 *pDatabase;     // chunk 4, inside the caller's buffer
    int32 lCount;
    char szError[160];
};

// Checks a file. The clips point into pData, which must stay while they are used.
bool ModAnimFileOpen(const uint8 *pData, size_t lSize, SModAnimFile *pFile);
// Clip i. False for a clip the game cannot play, with szError set.
bool ModAnimFileClip(SModAnimFile *pFile, int32 i, SModAnimClip *pClip);

// Gives a bone or pose name's id in the scene, or -1.
typedef int32 (*ModAnimFindId)(void *pContext, bool bPose, const char *pszName);
// Copies a stream with the file's bone or pose ids changed to the scene's.
void ModAnimFileCopyStream(const SModAnimFile *pFile, const SModAnimClip *pClip, int32 lStream, uint8 *pOut,
    ModAnimFindId pFind, void *pContext);

#endif
