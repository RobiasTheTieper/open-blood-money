#pragma once

#include "engine/drawing/old/zoldviewentry.h"

inline void SortDrawEntries(ZSortEntry *entries, uint32 count, ZSortEntry *scratch)
{
    if (count < 32) {
        for (uint32 i = 1; i < count; ++i) {
            ZSortEntry entry = entries[i];
            uint32 j = i;
            while (j && entry.m_lValue < entries[j - 1].m_lValue) {
                entries[j] = entries[j - 1];
                --j;
            }
            entries[j] = entry;
        }
        return;
    }
    for (uint32 shift = 0; shift < 32; shift += 8) {
        uint32 offsets[256] = {};
        for (uint32 i = 0; i < count; ++i)
            ++offsets[(entries[i].m_lValue >> shift) & 255];
        uint32 start = 0;
        for (uint32 i = 0; i < 256; ++i) {
            uint32 size = offsets[i];
            offsets[i] = start;
            start += size;
        }
        for (uint32 i = 0; i < count; ++i) {
            uint32 key = (entries[i].m_lValue >> shift) & 255;
            scratch[offsets[key]++] = entries[i];
        }
        ZSortEntry *previous = entries;
        entries = scratch;
        scratch = previous;
    }
}
