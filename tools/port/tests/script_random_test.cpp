#include "engine/zstdlib/_sdl/scriptrandomsdl.h"
#include <stdio.h>

int main()
{
    ScriptRandomStreams baseline, busy;
    baseline.Reset(23);
    busy.Reset(23);
    // Insert owners out of order across several allocations. Full scene
    // references sharing a low half must still identify different records.
    for (unsigned i = 0; i < 1024; ++i) {
        const uint32_t owner = i & 1 ? i : 0x40000000u + 1024 - i;
        for (int kind = 0; kind < SCRIPT_ROLL_COUNT; ++kind)
            busy.Next(owner, static_cast<ScriptRoll>(kind));
    }
    const uint32_t actor = 0x10001u;
    // A kick may start partway through a scheduler interval. Use quantized
    // game ticks and both consumers, then fire again before the interval ends.
    for (unsigned shot = 0; shot < 2; ++shot) {
        busy.BeginRecoil(actor);
        for (unsigned frame = 0; frame < 5; ++frame) {
            int rolls[4];
            for (int i = 0; i < 4; ++i)
                rolls[i] = baseline.Next(actor, SCRIPT_RECOIL);
            for (unsigned step = 0; step < 4; ++step) {
                unsigned tick = 3191 + shot * 162 + (frame * 4 + step) * 1024 / 120;
                busy.RecoilRoll(actor + 1, tick);
                for (int i = 0; i < 4; ++i)
                    if (busy.RecoilRoll(actor, tick) != rolls[i])
                        return 1;
            }
        }
    }
    // Sample aim at four renders per gameplay interval. Even an ordinary
    // action between renders must not change the cached aim selection.
    for (unsigned interval = 0; interval < 100; ++interval) {
        const bool hasRecoil = interval % 2 == 0;
        const int recoil = hasRecoil ? baseline.Next(actor, SCRIPT_ANIMATION) : -1;
        const int hold = baseline.Next(actor, SCRIPT_ANIMATION);
        for (int render = 0; render < 4; ++render) {
            if ((hasRecoil && busy.AimRoll(actor, interval, true) != recoil)
                || busy.AimRoll(actor, interval, false) != hold)
                return 1;
            if (render == 1 && busy.Next(actor, SCRIPT_ANIMATION) != baseline.Next(actor, SCRIPT_ANIMATION))
                return 1;
        }
    }
    busy.Reset(23);
    baseline.Reset(23);
    if (busy.AimRoll(actor, 99, false) != baseline.Next(actor, SCRIPT_ANIMATION))
        return 1;
    int first = -1;
    for (int i = 0; i < 1000; ++i) {
        int expected = baseline.Next(actor, SCRIPT_DECISION);
        if (!i)
            first = expected;
        busy.Next(1, SCRIPT_DECISION);
        busy.Next(actor, SCRIPT_POSITION);
        busy.Next(actor, SCRIPT_WAYPOINT);
        busy.Next(actor, SCRIPT_UPDATE_SPREAD);
        busy.Next(actor + 1, SCRIPT_ANIMATION);
        busy.Next(actor + 1, SCRIPT_RAGDOLL);
        if (busy.Next(actor, SCRIPT_RAGDOLL) != baseline.Next(actor, SCRIPT_RAGDOLL)) {
            fprintf(stderr, "Ragdoll constraint changed at roll %d\n", i);
            return 1;
        }
        if (busy.Next(actor, SCRIPT_ANIMATION) != baseline.Next(actor, SCRIPT_ANIMATION)) {
            fprintf(stderr, "Animation selection changed at roll %d\n", i);
            return 1;
        }
        if (expected < 0 || expected > 32767 || busy.Next(actor, SCRIPT_DECISION) != expected) {
            fprintf(stderr, "Script decision changed at roll %d\n", i);
            return 1;
        }
    }
    busy.Reset(23);
    if (busy.Next(actor, SCRIPT_DECISION) != first)
        return 1;
    busy.Reset(47);
    if (busy.Next(actor, SCRIPT_DECISION) == first)
        return 1;
    // Repeated actions, even on the same actor, must not advance the
    // explosion location, drop spin or timing of another interaction.
    const ScriptRoll interactions[] = {
        SCRIPT_EXPLOSION, SCRIPT_BLOOD_TRAIL, SCRIPT_DISARM, SCRIPT_DROP, SCRIPT_IDLE_LOOK
    };
    for (ScriptRoll kind : interactions) {
        busy.Reset(23);
        baseline.Reset(23);
        for (int i = 0; i < 32; ++i) {
            for (ScriptRoll other : interactions) {
                busy.Next(actor + 1, other);
                if (other != kind)
                    busy.Next(actor, other);
            }
            if (busy.Next(actor, kind) != baseline.Next(actor, kind))
                return 1;
        }
    }

    return 0;
}
