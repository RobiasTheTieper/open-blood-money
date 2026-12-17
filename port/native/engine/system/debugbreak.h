#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_DEBUGBREAK_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_DEBUGBREAK_H

inline void ZDebugBreak()
{
    __builtin_trap();
}

#endif
