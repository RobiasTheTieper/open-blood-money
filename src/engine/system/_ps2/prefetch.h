#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_PREFETCH_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_PREFETCH_H

#define ZPrefetch(pAddress) \
    __asm__ __volatile__("pref 0,%0" : : "m"(*(const int *)(pAddress)))

#endif
