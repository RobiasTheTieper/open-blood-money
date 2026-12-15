#include "engine/zstdlib/string_memory_manager.h"
#include "openblood/crt.h"

#ifndef OPENBLOOD_PLACEMENT_NEW
#define OPENBLOOD_PLACEMENT_NEW
inline void *operator new(size_t, void *place) throw() { return place; }
#endif

// 0x00126bf4: ZRTStringObject::ZRTStringObject (20 bytes)
ZRTStringObject::ZRTStringObject(uint32 size) : ZRTStringHeader(false, size) {}

// 0x00126c08: ZRTStringObject::~ZRTStringObject (28 bytes)
ZRTStringObject::~ZRTStringObject() {}

// 0x00126c24: ZRTStringObject::operator delete (100 bytes)
void ZRTStringObject::operator delete(void *address) {
    ZStringMemoryManager::Instance().Free(static_cast<ZRTStringObject *>(address));
}

// 0x00126c88: ZStringMemoryManager::ZStringMemoryManager (228 bytes)
ZStringMemoryManager::ZStringMemoryManager(unsigned int buffer_size) {
    const uint32 real_buffer_size = buffer_size & ~m_Alignment;
    const uint32 header_offset = sizeof(ZFreeFooter);
    m_Buffer = new char[real_buffer_size + header_offset + sizeof(ZFreeFooter)];
    new (m_Buffer + header_offset + real_buffer_size) ZBufferTerminator;
    m_FreeList.m_Head.AddPrev(new (m_Buffer + header_offset) ZFreeHeader(real_buffer_size));
    new (m_Buffer) ZRTStringHeader(false, 0);
}

// 0x00126d6c: ZStringMemoryManager::~ZStringMemoryManager (268 bytes)
ZStringMemoryManager::~ZStringMemoryManager() {
    for (uint32 c = HashKeySize - 1; c != static_cast<uint32>(-1); c--) {
        ZListIterator<ZRTStringObject> object = m_HashTable[c].Begin();
        while (object != m_HashTable[c].End()) {
            ZRTStringObject *stringObject = object;
            ++object;
            delete stringObject;
        }
    }
    m_FreeList.UnlinkAll();
    ::operator delete(m_Buffer);
}

// 0x00126e78: ZStringMemoryManager::Alloc (332 bytes)
ZRTStringObject *ZStringMemoryManager::Alloc(const char *string) {
    uint32 length = strlen(string) + 1;
    uint32 size = Max<uint32>((length + sizeof(ZRTStringObject) + 3) & ~3u, 16u);
    ZFreeHeader *block = FindFreeBlock(size);
    if (block) {
        void *address = block->Resize(size);
        if (!address) {
            size = block->GetSize();
            block->Unlink();
            address = block;
        }
        new (address) ZRTStringObject(size);
        memcpy(static_cast<ZRTStringObject *>(address) + 1, string, length);
        static_cast<char *>(address)[size - 1] = 0;
        return static_cast<ZRTStringObject *>(address);
    }
    return 0;
}

// 0x00126fc4: ZStringMemoryManager::Free (372 bytes)
void ZStringMemoryManager::Free(ZRTStringObject *string_object) {
    uint32 size = string_object->GetSize();
    ZFreeHeader *previous = GetPrevIfFree(reinterpret_cast<const char *>(string_object));
    ZFreeHeader *next = reinterpret_cast<ZFreeHeader *>(reinterpret_cast<char *>(string_object) + size);
    if (next->IsFreeHeader()) {
        size += next->GetSize();
        next->Unlink();
    }
    if (previous) {
        previous->Extend(size);
    } else {
        ZFreeHeader *block = new (string_object) ZFreeHeader(size);
        m_FreeList.m_Head.AddPrev(block);
    }
}

// 0x00127138: ZStringMemoryManager::FindFreeBlock (84 bytes)
ZStringMemoryManager::ZFreeHeader *ZStringMemoryManager::FindFreeBlock(uint32 size) {
    for (ZListIterator<ZFreeHeader> block = m_FreeList.Begin(); block != m_FreeList.End(); ++block) {
        if (block->IsLargeEnough(size))
            return block;
    }
    return 0;
}

// 0x0012718c: ZStringMemoryManager::GetPrevIfFree (64 bytes)
ZStringMemoryManager::ZFreeHeader *ZStringMemoryManager::GetPrevIfFree(const char *address) {
    const ZFreeFooter *footer = reinterpret_cast<const ZFreeFooter *>(address) - 1;
    if (footer->m_NonZero) {
        const char *blockAddress = reinterpret_cast<const char *>(footer) - uint32(footer->m_Size) + sizeof(ZFreeFooter);
        return reinterpret_cast<ZFreeHeader *>(const_cast<char *>(blockAddress));
    }
    return 0;
}

// 0x001271cc: ZStringMemoryManager::GetHashCode (56 bytes)
unsigned int ZStringMemoryManager::GetHashCode(const char *string) {
    unsigned int hash = 0;
    while (*string) {
        hash = (hash << 3) + *string;
        string++;
    }
    return hash & m_Mask;
}

// 0x00127204: ZStringMemoryManager::GetStringObject (192 bytes)
ZRTStringObject *ZStringMemoryManager::GetStringObject(const char *string) {
    if (string) {
        ZList<ZRTStringObject, true> &bucket = m_HashTable[GetHashCode(string)];
        for (ZListIterator<ZRTStringObject> object = bucket.Begin(); object != bucket.End(); ++object) {
            if (strcmp(reinterpret_cast<const char *>(static_cast<ZRTStringObject *>(object) + 1), string) == 0)
                return object;
        }
        ZRTStringObject *object = Alloc(string);
        bucket.m_Head.AddNext(object);
        return object;
    }
    return 0;
}

// 0x001272c4: __tcf_0 (28 bytes)

// 0x0043a4d0: Max<unsigned int> (24 bytes)
template const unsigned int &Max<unsigned int>(const unsigned int &, const unsigned int &);

// 0x0043a4e8: ZList<ZRTStringObject, true, 0>::DeleteAll (100 bytes)
template void ZList<ZRTStringObject, true, 0>::DeleteAll();
