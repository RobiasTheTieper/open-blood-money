#ifndef OPENBLOOD_SCRIPT_RANDOM_SDL_H
#define OPENBLOOD_SCRIPT_RANDOM_SDL_H

#include "openblood/scriptrandom.h"
#include <SDL3/SDL.h>

struct ScriptRandomState {
    uint32_t owner;
    uint32_t seeds[SCRIPT_ROLL_COUNT];
    unsigned aimInterval;
    int aimRolls[2];

    // Diffuse consecutive scene references before starting the game LCG.
    static uint32_t Mix(uint32_t n)
    {
        n ^= n >> 16;
        n *= 0x7feb352du;
        n ^= n >> 15;
        n *= 0x846ca68bu;
        return n ^ (n >> 16);
    }

    void Init(uint32_t seed, uint32_t ref)
    {
        owner = ref;
        aimInterval = 0;
        aimRolls[0] = aimRolls[1] = -1;
        for (unsigned i = 0; i < SCRIPT_ROLL_COUNT; ++i)
            seeds[i] = Mix(seed ^ Mix(ref + i * 0x8000u));
    }

    int Next(ScriptRoll kind)
    {
        uint32_t &n = seeds[kind];
        n = n * 0x10dcdu + 1u;
        return (n >> 8) & 0x7fff;
    }
};

// Only objects that draw a number need a record. References can be sparse
// (including static geometry references), so never index memory by a REF.
class ScriptRandomStreams {
public:
    ScriptRandomStreams() : m_rolls(0), m_count(0), m_capacity(0), m_seed(0) {}
    ~ScriptRandomStreams() { SDL_free(m_rolls); }

    void Reset(uint32_t seed)
    {
        m_seed = seed;
        m_count = 0;
    }

    int Next(uint32_t ref, ScriptRoll kind)
    {
        ScriptRandomState *state = FindOrCreate(ref);
        return state ? state->Next(kind) : -1;
    }

    // Holding and recoil can each require a variation. Preserve the order
    // of the original draws, including weapons with only one layer.
    int AimRoll(uint32_t ref, unsigned interval, bool recoil)
    {
        ScriptRandomState *state = FindOrCreate(ref);
        if (!state)
            return -1;
        if (state->aimInterval != interval) {
            state->aimInterval = interval;
            state->aimRolls[0] = state->aimRolls[1] = -1;
        }
        int &roll = state->aimRolls[recoil ? 1 : 0];
        if (roll < 0)
            roll = state->Next(SCRIPT_ANIMATION);
        return roll;
    }

private:
    ScriptRandomState *FindOrCreate(uint32_t ref)
    {
        size_t lo = 0, hi = m_count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (m_rolls[mid].owner < ref)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo == m_count || m_rolls[lo].owner != ref) {
            if (m_count == m_capacity) {
                size_t capacity = m_capacity ? m_capacity * 2 : 128;
                void *p = SDL_realloc(m_rolls, capacity * sizeof(*m_rolls));
                if (!p)
                    return 0;
                m_rolls = static_cast<ScriptRandomState *>(p);
                m_capacity = capacity;
            }
            SDL_memmove(m_rolls + lo + 1, m_rolls + lo, (m_count - lo) * sizeof(*m_rolls));
            m_rolls[lo].Init(m_seed, ref);
            ++m_count;
        }
        return m_rolls + lo;
    }

    ScriptRandomStreams(const ScriptRandomStreams &);
    ScriptRandomStreams &operator=(const ScriptRandomStreams &);
    ScriptRandomState *m_rolls;
    size_t m_count, m_capacity;
    uint32_t m_seed;
};

#endif
