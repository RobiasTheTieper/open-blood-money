#include "engine/system/poolallocreftab.h"
#include "engine/geomsextend/zfactoryproducer.h"
#include "openblood/crt.h"
#include "openblood/replaceable.h"

// 0x001341cc: ZPoolAllocRefTab::ZPoolAllocRefTab (72 bytes)
ZPoolAllocRefTab::ZPoolAllocRefTab(ZPoolAllocator *pAllocator, int32 pPoolSize, int32 pUserData)
    : REFTAB(pPoolSize, pUserData) {
    m_pAllocator = pAllocator;
}

// 0x00134214: ZPoolAllocRefTab::ZPoolAllocRefTab (72 bytes)
ZPoolAllocRefTab::ZPoolAllocRefTab(ZPoolAllocator *pAllocator) : REFTAB(0x20, 0) {
    m_pAllocator = pAllocator;
}

// 0x0013425c: ZPoolAllocRefTab::NewBlock (92 bytes)
TabBlk *ZPoolAllocRefTab::NewBlock() {
    TabBlk *pBlock = static_cast<TabBlk *>(m_pAllocator->Alloc(BlkSize * sizeof(REF) + sizeof(TabBlk)));
    memset(pBlock, 0x22, BlkSize * sizeof(REF) + sizeof(TabBlk));
    return pBlock;
}

// 0x001342b8: ZPoolAllocRefTab::DeleteBlock (24 bytes)
void ZPoolAllocRefTab::DeleteBlock(TabBlk *pTabBlk) {
    m_pAllocator->Free(pTabBlk);
}

// 0x001342d0: ZPoolAllocLinkSortRefTab::ZPoolAllocLinkSortRefTab (72 bytes)
ZPoolAllocLinkSortRefTab::ZPoolAllocLinkSortRefTab(ZPoolAllocator *pAllocator, int32 pPoolSize, int32 pUserData)
    : LINKSORTREFTAB(pPoolSize, pUserData) {
    m_pAllocator = pAllocator;
}

// 0x00134318: ZPoolAllocLinkSortRefTab::NewBlock (36 bytes)
TabBlk *ZPoolAllocLinkSortRefTab::NewBlock() {
    return static_cast<TabBlk *>(m_pAllocator->Alloc(BlkSize * sizeof(REF) + sizeof(TabBlk)));
}

// 0x0013433c: ZPoolAllocLinkSortRefTab::DeleteBlock (24 bytes)
void ZPoolAllocLinkSortRefTab::DeleteBlock(TabBlk *pTabBlk) {
    m_pAllocator->Free(pTabBlk);
}

// 0x00134354: ZPoolAllocLinkSortRefTab::RemoveFreeStack (60 bytes)
OBM_FN void ZPoolAllocLinkSortRefTab::RemoveFreeStack() {
    FreeStack->Clear();
    m_pAllocator->Free(FreeStack);
}

// 0x00134390: ZPoolAllocLinkSortRefTab::CreateFreeStack (84 bytes)
OBM_FN void ZPoolAllocLinkSortRefTab::CreateFreeStack() {
    FreeStack = new (m_pAllocator->Alloc(sizeof(ZPoolAllocRefTab))) ZPoolAllocRefTab(m_pAllocator, 8, 0);
}

// 0x0043b470: ZPoolAllocRefTab::~ZPoolAllocRefTab (36 bytes)
ZPoolAllocRefTab::~ZPoolAllocRefTab() {}

// 0x0043b494: ZPoolAllocRefTab::~ZPoolAllocRefTab (52 bytes)

// 0x0043b4c8: ZPoolAllocLinkSortRefTab::~ZPoolAllocLinkSortRefTab (36 bytes)
ZPoolAllocLinkSortRefTab::~ZPoolAllocLinkSortRefTab() {
}

// 0x0043b4ec: ZPoolAllocLinkSortRefTab::~ZPoolAllocLinkSortRefTab (52 bytes)
