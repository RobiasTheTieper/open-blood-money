#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_EXIT_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_EXIT_H

#include <stdlib.h>

inline void ZJumpToExit() {
    _Exit(EXIT_SUCCESS);
}

inline void ZJumpToFunction(void (*pFunction)(const char *), const char *pArgument) {
    pFunction(pArgument);
}

#endif
