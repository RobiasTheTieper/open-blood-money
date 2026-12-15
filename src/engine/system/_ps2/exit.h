#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_EXIT_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_EXIT_H

inline void ZJumpToExit() {
    __asm__ __volatile__("j _exit\n\tnop");
}

inline void ZJumpToFunction(void (*pFunction)(const char *), const char *pArgument) {
    __asm__ __volatile__("move $4, %1\n\tjr %0\n\tnop" : : "r"(pFunction), "r"(pArgument) : "$4");
}

#endif
