#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_SYNC_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_SYNC_H

inline void ZSyncMemory() {
    __asm__ __volatile__("sync");
}

#endif
