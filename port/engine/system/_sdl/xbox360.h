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

// The Xbox 360's menu and HUD fonts are drawn at twice the PS2's size; the
// scene conversion halves their glyphs' metrics (SGlyph) and rounds each up.
// The glyph's padding byte then holds XBOX_GLYPH_HALF_MARK and a bit for each
// value that was odd, one half unit more than its exact half.
enum {
    XBOX_GLYPH_HALF_START_X = 0x01,
    XBOX_GLYPH_HALF_START_Y = 0x02,
    XBOX_GLYPH_HALF_END_X = 0x04,
    XBOX_GLYPH_HALF_END_Y = 0x08,
    XBOX_GLYPH_HALF_ADVANCE_X = 0x10,
    XBOX_GLYPH_HALF_ADVANCE_Y = 0x20,
    XBOX_GLYPH_HALF_MARK = 0x40,
    XBOX_GLYPH_HALF_MARK_MASK = 0xc0
};
void *Xbox360Read(const SZipArchive *archive, SXboxScene **scene, uint32 index, size_t *size);
void Xbox360Close(SXboxScene *scene);

#endif
