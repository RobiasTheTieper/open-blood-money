#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_SYNC_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_SYNC_H

inline void ZSyncMemory()
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

#endif
