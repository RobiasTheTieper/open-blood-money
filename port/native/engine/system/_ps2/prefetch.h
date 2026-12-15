#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_PREFETCH_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_PREFETCH_H

#define ZPrefetch(pAddress) __builtin_prefetch(pAddress)

#endif
