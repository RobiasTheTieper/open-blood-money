#ifndef OPENBLOOD_SCRIPT_RANDOM_H
#define OPENBLOOD_SCRIPT_RANDOM_H

#include <stdint.h>

// Keep the engine's 15-bit rolls. A character's dialogue and decisions
// must not depend on how many particles, animations or other actors ran
// between calls. Searching for a point also consumes its own sequence.
enum ScriptRoll {
    SCRIPT_DECISION,
    SCRIPT_POSITION,
    SCRIPT_LIST,
    SCRIPT_WAYPOINT,
    SCRIPT_SPEECH,
    SCRIPT_ACTION,
    SCRIPT_GAIT,
    SCRIPT_LOOK,
    SCRIPT_AIM,
    SCRIPT_DRAW,
    SCRIPT_SPREAD,
    SCRIPT_RECOIL,
    SCRIPT_ANIMATION,
    SCRIPT_UPDATE_SPREAD,
    SCRIPT_RAGDOLL,
    SCRIPT_LOCKPICK,
    SCRIPT_CROWD,
    SCRIPT_EXPLOSION,
    SCRIPT_BLOOD_TRAIL,
    SCRIPT_DISARM,
    SCRIPT_DROP,
    SCRIPT_IDLE_LOOK,
    SCRIPT_ROLL_COUNT
};

void ResetScriptRandom(uint32_t seed);
void BeginRecoil(uint32_t owner);
float RecoilRoll(uint32_t owner);
int ScriptRandomFor(uint32_t owner, ScriptRoll kind);
float AimAnimationRoll(uint32_t owner, bool recoil);
int ScriptRandom(ScriptRoll kind);
inline float ScriptFRandFor(uint32_t owner, ScriptRoll kind)
{
    return ScriptRandomFor(owner, kind) / 32768.0f;
}

inline float ScriptFRand(ScriptRoll kind)
{
    return ScriptRandom(kind) / 32768.0f;
}

#endif
