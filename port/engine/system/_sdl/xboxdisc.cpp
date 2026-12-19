#include "engine/system/_sdl/xbox360.h"
#include "engine/system/_sdl/portbytes.h"
#include "engine/system/_sdl/portstring.h"
#include <SDL3/SDL.h>
#include <set>
#include <vector>

namespace {

struct Directory {
    // Keep paths local to the helper heap. libstdc++ string concatenation
    // can allocate through the game's operator new and release via host free.
    char path[sizeof(SXboxEntry::name) + 1]; // allow a trailing slash
    uint32 sector;
    uint32 size;
};

bool Read(SDL_IOStream *image, uint64 offset, void *data, size_t size)
{
    return SDL_SeekIO(image, offset, SDL_IO_SEEK_SET) >= 0 && SDL_ReadIO(image, data, size) == size;
}

bool GameFile(const char *name)
{
    if (!SDL_strcasecmp(name, "preloaded.zip") || !SDL_strcasecmp(name, "Xbox2_Eng.str"))
        return true;
    if (!SDL_strncasecmp(name, "Xbox2_Eng.s0", 12))
        return name[12] >= '1' && name[12] <= '9' && !name[13];
    if (!SDL_strncasecmp(name, "Scenes/", 7))
        return PortEndsWithNoCase(name, ".zip") || PortEndsWithNoCase(name, ".whd") || PortEndsWithNoCase(name, ".wav");
    return !SDL_strncasecmp(name, "Movies/", 7) && PortEndsWithNoCase(name, ".wmv");
}

bool ReadVolume(SDL_IOStream *image, uint64 &base, uint8 (&header)[28])
{
    for (uint32 partition : { 0xfd90000, 0x2080000, 0 }) {
        base = partition;
        if (Read(image, base + 32 * DISC_SECTOR_SIZE, header, sizeof(header)) &&
            !SDL_memcmp(header, "MICROSOFT*XBOX*MEDIA", 20))
            return true;
    }
    return false;
}

bool ReadIndex(SDL_IOStream *image, SXboxEntry *files, size_t capacity, size_t *count)
{
    const Sint64 size = SDL_GetIOSize(image);
    uint8 header[28];
    uint64 base;
    if (size < 0 || !ReadVolume(image, base, header))
        return false;
    const char *names[] = { "default.xex", "Scenes/HitmanBloodMoney.zip", "Scenes/M00/M00_main.zip", "Xbox2_Eng.str" };
    const char *signatures[] = { "XEX2", "PK\003\004", "PK\003\004", "IOISNDSTREAM" };
    unsigned found = 0;
    unsigned audio = 0;
    std::vector<Directory> pending = { { "", PortReadU32LE(header + 20), PortReadU32LE(header + 24) } };
    std::set<uint32> visited;
    size_t entries = 0;
    while (!pending.empty()) {
        Directory dir = pending.back();
        pending.pop_back();
        const size_t prefix = SDL_strlen(dir.path);
        if (!visited.insert(dir.sector).second || visited.size() > 512 || dir.size > 1024 * 1024 || dir.size < 14)
            return false;
        std::vector<uint8> data(dir.size);
        if (!Read(image, base + uint64(dir.sector) * DISC_SECTOR_SIZE, data.data(), data.size()))
            return false;
        std::vector<size_t> nodes = { 0 };
        std::set<size_t> seen;
        while (!nodes.empty()) {
            size_t pos = nodes.back();
            nodes.pop_back();
            if (++entries > 4096 || pos + 14 > data.size() || !seen.insert(pos).second)
                return false;
            const uint8 *node = data.data() + pos;
            for (size_t i : { 0, 2 }) {
                uint16 link = PortReadU16LE(node + i);
                if (link)
                    nodes.push_back(link * 4);
            }
            uint32 sector = PortReadU32LE(node + 4);
            uint32 length = PortReadU32LE(node + 8);
            uint64 offset = base + uint64(sector) * DISC_SECTOR_SIZE;
            size_t chars = node[13];
            if (!chars || pos + 14 + chars > data.size() || prefix + chars >= sizeof(SXboxEntry::name) ||
                offset + length > uint64(size))
                return false;
            const uint8 *name = node + 14;
            for (size_t i = 0; i < chars; ++i) {
                const uint8 c = name[i];
                if (c < 32 || c >= 127 || c == '/' || c == '\\' || c == ':')
                    return false;
            }
            const uint8 last = name[chars - 1];
            if (last == '.' || last == ' ')
                return false;
            char *path = dir.path;
            SDL_memcpy(path + prefix, name, chars);
            path[prefix + chars] = 0;
            if (node[12] & 16) {
                path[prefix + chars] = '/';
                path[prefix + chars + 1] = 0;
                pending.push_back(dir);
                pending.back().sector = sector;
                pending.back().size = length;
                continue;
            }
            for (size_t i = 0; i < SDL_arraysize(names); ++i) {
                if (SDL_strcasecmp(path, names[i]))
                    continue;
                size_t len = SDL_strlen(signatures[i]);
                if (length < len || !Read(image, offset, header, len) || SDL_memcmp(header, signatures[i], len))
                    return false;
                found |= 1u << i;
            }
            if (!GameFile(path))
                continue;
            if (!SDL_strncasecmp(path, "Xbox2_Eng.", 10)) {
                unsigned segment = last == 'r' || last == 'R' ? 0 : last - '0';
                if (!length || length % 2 || length > 256000000 || (segment < 9 && length != 256000000))
                    return false;
                audio |= 1u << segment;
            }
            if (*count == capacity)
                return false;
            SXboxEntry &file = files[(*count)++];
            SDL_strlcpy(file.name, path, sizeof(file.name));
            file.offset = offset;
            file.size = length;
        }
    }
    return found == 15 && audio == 1023;
}

}

bool Xbox360Probe(const char *path)
{
    SDL_IOStream *image = SDL_IOFromFile(path, "rb");
    if (!image)
        return false;
    uint8 header[28];
    uint64 base;
    const bool found = ReadVolume(image, base, header);
    SDL_CloseIO(image);
    return found;
}

bool Xbox360Index(const char *path, SXboxEntry *files, size_t capacity, size_t *count)
{
    SDL_IOStream *image = SDL_IOFromFile(path, "rb");
    if (!image)
        return false;
    bool ok = ReadIndex(image, files, capacity, count);
    SDL_CloseIO(image);
    return ok;
}

void Xbox360SwapSamples(uint8 *data, uint32 size)
{
    for (size_t i = 0; i + 2 <= size; i += 2)
        std::swap(data[i], data[i + 1]);
}

void Xbox360WaveHeaders(uint8 *data, uint32 size)
{
    if (size < 16)
        return;
    PortWriteU32LE(data, PortReadU32BE(data));
    PortWriteU32LE(data + 4, PortReadU32BE(data + 4));
    for (size_t pos = 16; pos + 12 <= size;) {
        const uint8 flags = data[pos + 11];
        const size_t stride = flags == 0x82 ? 52 : flags == 1 ? 60
                                                              : 64;
        if (pos + stride > size)
            break;
        std::swap(data[pos + 8], data[pos + 9]);
        data[pos + 11] = 0;
        for (size_t field = 12; field < stride; field += 4)
            PortWriteU32LE(data + pos + field, PortReadU32BE(data + pos + field));
        pos += stride;
    }
}
