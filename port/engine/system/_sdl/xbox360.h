#ifndef OPENBLOOD_XBOX360_H
#define OPENBLOOD_XBOX360_H

#include "engine/system/_sdl/pczip.h"

struct SXboxEntry {
    char name[201];
    uint64 offset;
    uint32 size;
};

struct SXboxScene;

// Recognize an Xbox volume on a stream without a usable filename.
bool Xbox360Probe(const char *path);
bool Xbox360Index(const char *path, SXboxEntry *files, size_t capacity, size_t *count);
void Xbox360WaveHeaders(uint8 *data, uint32 size);
void Xbox360SwapSamples(uint8 *data, uint32 size);
bool ZipArchiveReadInto(const SZipArchive *archive, uint32 index, uint8 *data, size_t capacity);
bool Xbox360SceneMember(const char *name);
void *Xbox360Read(const SZipArchive *archive, SXboxScene **scene, uint32 index, size_t *size);
void Xbox360Close(SXboxScene *scene);

#endif
