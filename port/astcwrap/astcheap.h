#ifndef OPENBLOOD_PORT_ASTCWRAP_ASTCHEAP_H
#define OPENBLOOD_PORT_ASTCWRAP_ASTCHEAP_H

// Route the statically linked encoder, Xbox and world helpers to the host
// allocator. All translation units sharing their STL types must use this.
#if defined(__GNUC__) && !defined(__clang__)
// GCC 13 crashes in its allocation checker on asm labels for operator
// new/delete. Rename the references at assembly time on Linux (LP64).
__asm__(".set _Znwm, obm_astc_alloc\n"
        ".set _Znam, obm_astc_alloc\n"
        ".set _ZdlPv, obm_astc_free\n"
        ".set _ZdaPv, obm_astc_free");
#else
#include "engine/system/_sdl/portoverride.h"
#include <new>

void *operator new(std::size_t) OBM_SYMBOL(obm_astc_alloc);
void *operator new[](std::size_t) OBM_SYMBOL(obm_astc_alloc);
void operator delete(void *) noexcept OBM_SYMBOL(obm_astc_free);
void operator delete[](void *) noexcept OBM_SYMBOL(obm_astc_free);
#endif

#endif
