#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_DEBUGBREAK_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_DEBUGBREAK_H

inline void ZDebugBreak() {
    __asm__ __volatile__("break");
}

#endif
