#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_POOLALLOCATOR_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_POOLALLOCATOR_H

#include "openblood/engine_types.h"
class ZPoolAllocator {
public:
    struct ZBlockHeader {
        uint32 size;
        char *pointer;
    };

    struct ZAllocHeader {
        uint32 size;
    };

    ZPoolAllocator(void *pBuffer, uint32 iSize, const char *pName, bool bDebug);
    ~ZPoolAllocator();
    void *Alloc(uint32 size);
    void Free(void *p);
    void Reset(void *pBuffer, uint32 iSize, bool bDebug);
    static void CheckAllPools();
    static void ReportHighWaterMarks();
    void CheckPool();
    void ReportHighWaterMark();
    static void ResetAll();

    uint32 m_iAllocated; // 0x0
    uint32 m_iHighWaterMark; // 0x4
    const char *m_pName; // 0x8
    static ZPoolAllocator *s_PoolAllocators[32];
    static uint8 s_iNumPoolAllocators;
private:
    char *m_pBuffer; // 0xc
    uint32 m_iSize; // 0x10
    ZBlockHeader *m_pBlockDataBegin; // 0x14

    void AddBlock(char *pBlock, uint32 size);
    ZBlockHeader *FindBestBlock(uint32 size);
    void ShrinkBlock(ZBlockHeader *pBlockHeader, uint32 iAmountToShrink);
    void ExpandBlockRight(ZBlockHeader *pBlockHeader, uint32 iAmountToGrow);
    void ExpandBlockLeft(ZBlockHeader *pBlockHeader, uint32 iAmountToGrow);
    void RemoveBlock(ZBlockHeader *pBlockHeader);
    void SortBlockHeaders();
    static int BlockHeaderSort(const void *a, const void *b);
};

typedef char check_zpoolallocator_size[(sizeof(void *) != 4 || (sizeof(ZPoolAllocator) == 0x18)) ? 1 : -1];

#endif
