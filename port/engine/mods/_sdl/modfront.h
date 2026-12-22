#pragma once
// The game's own screens around a standalone level: the briefing, the
// debriefing and the newspaper (docs/modding/levels/mission-script.md,
// "Briefing and results"). The scenes come from the player's installation:
// M01's briefing and debriefing, and a newspaper page put together from
// several missions. What they say and show comes from the level's mission
// (lua/frontend.lua), in memory. A mod holds none of the game's files.
#include <stddef.h>
#include <stdint.h>

class IOLegacyFilesystem_t;
struct lua_State;

enum EModFront {
    MOD_FRONT_BRIEFING = 1, // the briefing before the mission and during it
    MOD_FRONT_RESULTS = 2 // the debriefing, the newspaper and the failure menu
};

// Reads the active level's mission file for what its screens show. Without a
// standalone level or its mission it only forgets the last level's.
void ModFrontPrepare();
// Whether the active level uses these screens of the game.
bool ModFrontUses(EModFront part);
// Whether the debriefing is followed by a newspaper.
bool ModFrontNewspaper();
// The game shows one of the level's briefing, debriefing or newspaper scenes.
bool ModFrontScene();

// The scenes of OBM are files of these missions.
const char *ModFrontResource(const char *path, char *out, size_t capacity);
const uint8_t *ModFrontMember(const char *path, size_t *size);
void ModFrontRelease();

// A text as the locale table stores it, its flags first, or null.
char *ModFrontText(const char *key);
void ModFrontSetText(const char *key, const char *text);
// The dollars that objective 1 to 6 of the level pays (moneyoverridesdl.cpp).
int ModFrontReward(int objective);
// The PNG of a slot ("1Picture", "Newspaper"), read from the mod. SDL_free it.
uint8_t *ModFrontPicture(const char *slot, size_t *size);
// How wide a unit of the menus is on the screen for its height, before a mission
// and in it.
double ModFrontBriefingUnit();
double ModFrontUnit();

// The recordings of the briefing, one for each part of its text.
bool ModFrontHasVoice();
void ModFrontPlayVoice(int part);
bool ModFrontVoicePlaying();
void ModFrontStopVoice();

// The functions lua/frontend.lua gets.
void ModFrontPushLibrary(lua_State *L);
// Runs the builder of `api` for a mission of a standalone level: "briefing",
// "mission" once it starts or "results".
void ModFrontBuild(lua_State *L, int api, int mission, const char *stage);
// Remembers the mission that a preview of the mission file defines.
void ModFrontDefined(lua_State *L, int api, int mission);
