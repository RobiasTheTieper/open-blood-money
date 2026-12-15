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
bool ModWorldActive();
bool ModWorldActorIdle(const _ScriptState *state);
bool ModWorldPrepare();
int ModWorldPreparationPercent();
void ModWorldCancelPreparation();
struct SModWorldZone {
    char name[96];
    float bounds[6];
};
const SModWorldZone *ModWorldZoneAt(const float *position);
const char *ModWorldRoom(const float *position, const char *fallback);
void ModWorldFinish();
void ModWorldFrame();

// Reserved action binding that uses the game's action menu and control scheme.
enum { MOD_ACTION_MENU = -2 };
bool ModWorldOfferAction(int slot, const char *label, const float *position);
void ModWorldQueueAction(int slot);
void ModWorldDispatchExit(REF controller);

struct SModWorldFog {
    float start;
    float end;
    uint32 color;
};
void ModWorldSetFog(const SModWorldFog &fog);
const SModWorldFog *ModWorldFog();
