#pragma once

#include "engine/drawing/old/zoldviewentry.h"

inline bool SameWaterReflectionEntries(const ZSortEntry *a, const ZSortEntry *b, uint32 length)
{
    enum { LAYER_FIRST_BLENDED = 15,
        MAX_TIED_ENTRIES = 64 };
    const uint32 subListMask = ZSortEntry::SUBLIST_MASK << ZSortEntry::SUBLIST_SHIFT;
    for (uint32 i = 0; i < length;) {
        const ZSortEntry &left = a[i];
        const ZSortEntry &right = b[i];
        if ((left.m_lValue ^ right.m_lValue) & ~subListMask)
            return false;
        if (left.m_pPrimInstViewEntry == right.m_pPrimInstViewEntry) {
            ++i;
            continue;
        }
        if (left.Layer() >= LAYER_FIRST_BLENDED)
            return false;
        const ZPrimInstViewEntry *remaining[MAX_TIED_ENTRIES];
        uint32 count = 0;
        const uint32 start = i;
        while (i < length && a[i].m_lValue == left.m_lValue) {
            if (count == MAX_TIED_ENTRIES || b[i].m_lValue != right.m_lValue)
                return false;
            remaining[count++] = b[i].m_pPrimInstViewEntry;
            ++i;
        }
        for (uint32 j = start; j < i; ++j) {
            uint32 k = 0;
            while (k < count && remaining[k] != a[j].m_pPrimInstViewEntry)
                ++k;
            if (k == count)
                return false;
            remaining[k] = remaining[--count];
        }
    }
    return true;
}
