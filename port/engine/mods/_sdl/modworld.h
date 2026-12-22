#pragma once

#include "openblood/engine_types.h"
#include <stddef.h>

class IOLegacyFilesystem_t;
struct _ScriptState;

// A virtual scene. The engine requests its normal members. The world reader
// supplies the mod's geometry and borrows only resources from the installation.
const char *ModWorldResource(const char *path, char *out, size_t capacity);
const uint8 *ModWorldMember(IOLegacyFilesystem_t *archive, const char *path, size_t *size);
void ModWorldRelease();
uint8 *ModWorldReadMember(IOLegacyFilesystem_t *source, const char *path, const char *ext, size_t *size);
// The list of a scene's doors starts anew: ending a scene frees its events
// without their destructors.
void ModWorldForgetDoors();
// Whether the level being played is a standalone one, and whether its own scene
// is open: not the briefing, debriefing or newspaper around it.
bool ModWorldLevel();
bool ModWorldActive();
bool ModWorldActorIdle(const _ScriptState *state);
bool ModWorldPrepare();
// Whether this is the texture of the sky and the pause map, which the level's
// lights do not reach.
bool ModWorldUnlit(uint32 texture);
// Why this level did not load the last time it was tried, or null.
const char *ModWorldError(const char *levelId);
int ModWorldPreparationPercent();
void ModWorldCancelPreparation();
struct SModWorldZone {
    char name[96];
    float bounds[6];
};
const SModWorldZone *ModWorldZoneAt(const float *position);
// Every room volume of the standalone level being played.
const SModWorldZone *ModWorldZones(size_t *count);
const char *ModWorldRoom(const float *position, const char *fallback);
void ModWorldFinish();
// Puts off the return to the launcher after the mission's end, to `seconds`
// from now. Does nothing while the mission runs.
void ModWorldStay(float seconds);
void ModWorldFrame();

// Reserved action binding that uses the game's action menu and control scheme.
enum {
    MOD_ACTION_MENU = -2,
    MOD_WORLD_OFFERS = 8
};
struct SModWorldOffer {
    int slot;
    const char *label;
    float position[3];
};
// Puts the actions 47 can take now into the game's action menu, the best first.
void ModWorldOfferActions(const SModWorldOffer *offers, int count);
void ModWorldQueueAction(int slot);
void ModWorldDispatchExit(REF controller);

struct SModWorldFog {
    float start;
    float end;
    uint32 color;
};
void ModWorldSetFog(const SModWorldFog &fog);
const SModWorldFog *ModWorldFog();
