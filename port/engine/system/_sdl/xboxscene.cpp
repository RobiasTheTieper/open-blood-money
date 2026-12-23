#include "engine/system/_sdl/xbox360.h"
#include "engine/system/_sdl/portbytes.h"
#include "engine/system/_sdl/portstring.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <zlib.h>

using Bytes = std::vector<uint8>;
using Handles = std::set<std::pair<size_t, size_t> >;

struct SXboxScene {
    Bytes geometry, properties, buffer;
    std::map<size_t, float> pictureScaleY;
    bool postMission = false;
    bool newspaper = false;
    std::set<size_t> filters, filterCollections, filterAnims;
    Handles cloth;
    size_t palettes = 0;
    size_t boxes = 0;
    size_t keyboard = 0;
};

namespace {

void Check(bool valid)
{
    if (!valid)
        throw "invalid Xbox scene data";
}

void Range(const Bytes &data, size_t pos, size_t size)
{
    Check(pos <= data.size() && size <= data.size() - pos);
}

size_t Word(const Bytes &data, size_t pos)
{
    Range(data, pos, 4);
    return PortReadU32BE(data.data() + pos);
}

size_t Little(const Bytes &data, size_t pos)
{
    Range(data, pos, 4);
    return PortReadU32LE(data.data() + pos);
}

size_t Short(const Bytes &data, size_t pos)
{
    Range(data, pos, 2);
    return (data[pos] << 8) | data[pos + 1];
}

size_t LittleShort(const Bytes &data, size_t pos)
{
    Range(data, pos, 2);
    return PortReadU16LE(data.data() + pos);
}

void Put(Bytes &data, size_t pos, uint32 value)
{
    Range(data, pos, 4);
    PortWriteU32LE(data.data() + pos, value);
}

size_t StringEnd(const Bytes &data, size_t pos)
{
    Range(data, pos, 1);
    auto end = std::find(data.begin() + pos, data.end(), 0);
    Check(end != data.end());
    return end - data.begin() + 1;
}

void Swap(Bytes &data, size_t pos, size_t end, size_t width = 4)
{
    Check(pos <= end && end <= data.size() && (end - pos) % width == 0);
    if (width == 2) {
        for (; pos < end; pos += 2)
            std::swap(data[pos], data[pos + 1]);
    } else if (width == 4) {
        for (; pos < end; pos += 4)
            PortWriteU32LE(data.data() + pos, PortReadU32BE(data.data() + pos));
    } else if (width == 8) {
        for (; pos < end; pos += 8)
            std::reverse(data.begin() + pos, data.begin() + pos + 8);
    }
}

void Restore(Bytes &data, const Bytes &raw, size_t pos, size_t end, size_t shorts = 0)
{
    Check(pos <= end && end <= data.size() && end <= raw.size());
    std::copy(raw.begin() + pos, raw.begin() + end, data.begin() + pos);
    if (shorts)
        Swap(data, pos, pos + shorts * 2, 2);
}

size_t Records(Bytes &data, size_t pos, const char *layout, size_t count, const Bytes *raw = nullptr)
{
    for (size_t i = 0; i < count; ++i) {
        size_t n = 0;
        for (const char *p = layout; *p; ++p) {
            if (*p >= '0' && *p <= '9') {
                n = n * 10 + *p - '0';
                continue;
            }
            size_t width = *p == 'B' ? 1 : *p == 'H' ? 2
                                                     : 4;
            size_t end = pos + (n ? n : 1) * width;
            if (raw)
                Restore(data, *raw, pos, end);
            Swap(data, pos, end, width);
            pos = end;
            n = 0;
        }
    }
    return pos;
}

void Shadows(Bytes &data, size_t pos, size_t size)
{
    size_t count = Word(data, pos), grid = Word(data, pos + 4);
    Check(8 + count * 32 <= size && grid <= size);
    Swap(data, pos, pos + 8);
    std::map<size_t, uint8> bitmaps;
    for (size_t p = pos + 8; p < pos + 8 + count * 32; p += 32) {
        size_t offset = Word(data, p + 24);
        if (offset)
            bitmaps[pos + offset] = data.at(p + 30);
        Swap(data, p, p + 28);
    }
    for (auto item : bitmaps) {
        size_t start = item.first;
        uint8 flags = item.second;
        size_t pixels = Short(data, start) * Short(data, start + 2);
        Swap(data, start, start + 4, 2);
        if ((flags & 0x18) == 0x18 && ((flags & 4) || !(flags & 2))) {
            size_t projection = start + 4;
            if (!(flags & 4))
                projection += (pixels / 8 + 4) & ~size_t(3);
            if (projection + 84 <= pos + size)
                Swap(data, projection, projection + 84);
        }
    }
    if (grid) {
        size_t start = pos + grid;
        Swap(data, start, start + 24);
        size_t cells = data.at(start + 24) * data.at(start + 25);
        Swap(data, start + 28, start + 28 + cells * 2, 2);
    }
}

void CrowdBones(Bytes &buf, const Bytes &raw, size_t setup, size_t bones)
{
    if (setup) {
        size_t count = Little(buf, setup + 8);
        Range(buf, setup + 12, count * 40);
        for (size_t p = setup + 12; p < setup + 12 + count * 40; p += 40) {
            Swap(buf, p, p + 24);
            Swap(buf, p + 36, p + 40);
        }
    }
    if (!bones)
        return;
    Restore(buf, raw, bones, bones + 4);
    Swap(buf, bones + 2, bones + 4, 2);
    for (size_t i = 0; i < buf[bones]; ++i) {
        size_t p = bones + Word(raw, bones + 44 + 4 * i);
        size_t count = Short(raw, p + 16) * raw.at(p + 18);
        size_t end = p + 28 + 14 * count;
        Restore(buf, raw, p, end);
        Swap(buf, p + 16, p + 18, 2);
        Swap(buf, p + 20, p + 28);
        Swap(buf, p + 28, end, 2);
    }
}

size_t Area(const Bytes &buf, size_t pos)
{
    size_t width = Little(buf, pos), height = Little(buf, pos + 4);
    Check(width <= buf.size() && height <= buf.size() && width * height <= buf.size() * 8);
    return width * height;
}

void FlowPlanes(Bytes &buf, size_t start)
{
    size_t pos = start + 24 + Area(buf, start + 16) * 4;
    for (int i = 0; i < 3; ++i) {
        size_t bytes = Area(buf, pos) / (i ? 1 : 8);
        pos += 8;
        Swap(buf, pos, pos + bytes);
        pos += bytes + (i ? 1024 : 0);
    }
}

void ParticleAnimation(Bytes &buf, const Bytes &raw, size_t start)
{
    size_t first = Word(raw, start), last = Word(raw, start + 4);
    Check(first < last);
    size_t slots = (last - first + 7) / 8;
    size_t data = start + 8;
    size_t header = data + ((2 + 3 * raw.at(data)) & ~1);
    size_t tail = header + 6 + (LittleShort(raw, header + 2) + slots) * 2;
    Restore(buf, raw, data, tail + 2 + LittleShort(raw, tail) * 2);
}

size_t Resource(const Bytes &data, size_t index, size_t begin)
{
    uint8 key[] = { 12, 0, 0, 0, 0, 9, 0, 0, 0, 2, 9, 0, 0, 0, 1, 1, 0, 0, 0, 1, 9 };
    PortWriteU32BE(key + 1, index);
    auto p = std::search(data.begin() + begin, data.end(), key, key + sizeof(key));
    return p == data.end() ? 0 : Word(data, p - data.begin() + sizeof(key));
}

struct Geometry {
    std::vector<size_t> types = { 0x100021 };
    std::set<size_t> keyboards;
    std::set<size_t> menuArrows;
};

void Properties(SXboxScene &scene, const Geometry &geometry, const Bytes &raw)
{
    Bytes &data = scene.properties, &buf = scene.buffer;
    Range(data, 0, 31);
    Check(!SDL_memcmp(data.data(), "IOPacked v0.1\0\1", 15) && Word(data, 15) == 13);
    data[14] = 0;
    size_t pos = 31 + Word(data, 27);
    Range(data, pos, 4);
    std::map<size_t, std::set<size_t> *> filterControllers;
    size_t index = 0;
    for (size_t i = 31; i < pos; ++index) {
        size_t end = StringEnd(data, i);
        const char *name = reinterpret_cast<const char *>(data.data() + i);
        if (!SDL_strcmp(name, "PostFilterBoxes"))
            scene.boxes = Resource(data, index, pos + 4);
        if (!SDL_strcmp(name, "PostFilterPalettes"))
            scene.palettes = Resource(data, index, pos + 4);
        if (!SDL_strcmp(name, "PostFilter") || !SDL_strcmp(name, "PostFilterSet"))
            filterControllers[index] = &scene.filters;
        if (!SDL_strcmp(name, "PostFilterCollection") || !SDL_strcmp(name, "CutSequencePostFilterCollection"))
            filterControllers[index] = &scene.filterCollections;
        if (!SDL_strcmp(name, "PostFilterAnim"))
            filterControllers[index] = &scene.filterAnims;
        i = end;
    }
    Swap(data, 15, 31);
    Swap(data, pos, pos + 4);
    pos += 4;
    size_t geom = 0, kind = 0, depth = 0, arrays = 0, drop = 0;
    std::set<size_t> *filterHandles = nullptr;
    uint8 tag = 0;
    Handles crowds;
    std::set<size_t> planes;
    std::vector<size_t> values, fields;
    while (pos < data.size()) {
        uint8 previous = tag;
        tag = data[pos++];
        if (tag == 2) {
            if (!depth && (!geom || previous != 12)) {
                kind = geometry.types.at(geom++);
                arrays = 0;
                values.clear();
                fields.clear();
            }
            ++depth;
            continue;
        }
        if (tag == 126) {
            Check(depth > 0);
            if (--depth)
                continue;
            if (kind == 0x100021 || kind == 0x10003f) {
                size_t exits = values.at(1), start = values.at(3);
                Range(buf, start, exits * 56);
                for (size_t p = start + 52; p < start + exits * 56; p += 56) {
                    Swap(buf, p, p + 4);
                    Swap(buf, p, p + 2, 2);
                }
            } else if (kind == 0x200046) {
                size_t width = values.at(1), height = values.at(2), handle = values.at(3);
                if (geometry.keyboards.count(geom - 1) && width == 726 && height == 574)
                    scene.keyboard = handle;
                // The newspaper page and photographs already use the PC
                // page coordinates. Only its dialog icon is doubled.
                const bool page = scene.newspaper && (width != 128 || height != 128);
                // PrevButton and NextButton use the original 32x32 canvas.
                // Halving it shifts the triangle above the label baseline.
                const bool arrow = width == 32 && height == 32 && geometry.menuArrows.count(geom);
                if (handle && !page && !arrow && (width != 1280 || height != 720)) {
                    // The results panels and noise/violence meters use the
                    // 1280x720 layout. Their 640x480 counterparts keep
                    // two thirds of the height. Other icons are 2x assets.
                    const bool panel = scene.postMission && ((width == 860 && height == 465) || (width == 836 && (height == 444 || height == 443)) || (width == 54 && height == 42));
                    scene.pictureScaleY[handle] = panel ? 2.0f / 3.0f : 0.5f;
                    Put(data, fields[1], (width + 1) / 2);
                    Put(data, fields[2], panel ? (height * 2 + 2) / 3 : (height + 1) / 2);
                }
            } else if (kind == 0x200458 || kind == 0x2000f6 || kind == 0x20011c) {
                Check(values.size() >= 2);
                size_t a = values[values.size() - 2], b = values.back();
                if (kind == 0x200458)
                    crowds.emplace(a, b);
                else if (b)
                    scene.cloth.emplace(a, b);
            } else if (kind == 0x2000ff) {
                for (size_t i : { 1, 2 }) {
                    if (values.at(i) != UINT32_MAX)
                        ParticleAnimation(buf, raw, values[i]);
                }
            } else if ((kind == 0x200457 || kind == 0x20045c) && values.at(1)) {
                planes.insert(values[1]);
            }
            filterHandles = nullptr;
            kind = 0;
            if (drop) {
                data.erase(data.begin() + drop, data.begin() + pos - 1);
                pos = drop + 1;
                drop = 0;
            }
            continue;
        }
        if (tag == 1 && depth == 1 && kind == 0x200464 && ++arrays == 3)
            drop = pos - 1;
        if (tag >= 124 && tag <= 127)
            continue;
        Check(tag >= 1 && tag <= 15);
        if (tag >= 5 && tag <= 7) {
            ++pos;
            continue;
        }
        // A controller name precedes its object. These five controllers each
        // serialize one integer, the handle of a filter, a collection or the
        // frames of an animated filter.
        if (tag == 12 && !depth && geom) {
            auto controller = filterControllers.find(Word(data, pos));
            filterHandles = controller == filterControllers.end() ? nullptr : controller->second;
        }
        if (tag == 9 && depth == 1 && filterHandles) {
            size_t handle = Word(data, pos);
            if (handle)
                filterHandles->insert(handle);
        }
        if (tag == 9 && kind) {
            fields.push_back(pos);
            values.push_back(Word(data, pos));
        }
        size_t width = tag == 8 ? 2 : tag == 11 ? 8
                                                : 4;
        size_t count = tag == 13 || tag == 15 ? Word(data, pos) : 0;
        Swap(data, pos, pos + width, width);
        pos += width;
        if (tag == 15) {
            Swap(data, pos, pos + count * 4);
            pos += count * 4;
        } else if (tag == 13) {
            Range(data, pos, count);
            if ((kind == 0x100021 || kind == 0x10003f) && count)
                Shadows(data, pos, count);
            pos += count;
        }
    }
    Check(pos == data.size() && !depth);
    for (auto pair : crowds)
        CrowdBones(buf, raw, pair.first, pair.second);
    for (size_t start : planes)
        FlowPlanes(buf, start);
}

void Animations(Bytes &data)
{
    size_t pos = 16;
    while (pos < data.size()) {
        size_t kind = Little(data, pos);
        size_t end = pos + (Little(data, pos + 4) & 0x3fffffff);
        size_t start = pos + 8;
        Check(end >= start && end <= data.size());
        if (kind == 4) {
            size_t count = Word(data, start);
            Swap(data, start, start + 52);
            Records(data, start + 52, "4H14I", count);
        } else if (kind == 5) {
            Swap(data, pos + 24, pos + Little(data, start));
        } else if (kind == 6) {
            Swap(data, (StringEnd(data, start) + 3) & ~size_t(3), end);
        } else if (kind == 7) {
            Swap(data, start, start + 4 + 8 * Word(data, start));
        } else if (kind == 8) {
            Swap(data, start, end);
        }
        pos = end;
    }
}

void Materials(Bytes &data)
{
    Bytes raw = data;
    Swap(data, 0, data.size());
    std::vector<size_t> stack;
    for (size_t t : { 0, 4 }) {
        size_t table = Word(raw, t);
        for (size_t i = 0; i < (t ? 2048 : 32); ++i) {
            size_t pos = Word(raw, table + i * 4);
            if (pos) {
                size_t name = Word(raw, pos);
                Restore(data, raw, name, StringEnd(raw, name));
                stack.push_back(Word(raw, pos + 28));
            }
        }
    }
    std::set<size_t> seen;
    while (!stack.empty()) {
        size_t pos = stack.back();
        stack.pop_back();
        if (!seen.insert(pos).second)
            continue;
        size_t start = Word(raw, pos + 4), length = Word(raw, pos + 8), kind = Word(raw, pos + 12);
        if (kind == 1) {
            Restore(data, raw, start, StringEnd(raw, start));
        } else if (kind == 3) {
            Range(data, start, length * 16);
            for (size_t i = 0; i < length; ++i)
                stack.push_back(start + i * 16);
        }
    }
}

struct Block {
    size_t start, size;
};

using Blocks = std::vector<Block>;

Blocks PrimitiveBlocks(const Bytes &data)
{
    size_t table = Word(data, 0), count = Word(data, 4);
    Range(data, table, count * 16);
    Blocks blocks;
    for (size_t i = 0; i < count; ++i) {
        size_t pos = table + 16 * i;
        Block block = { Word(data, pos), Word(data, pos + 4) };
        Check(!i || !block.size || block.start + block.size <= table);
        blocks.push_back(block);
    }
    return blocks;
}

struct Glyph {
    size_t pixels;
    int x, y, width, height;
};

size_t Pixels(const Bytes &tex, size_t slot, size_t width)
{
    Check(slot < 2048);
    size_t record = Word(tex, Word(tex, 0) + slot * 4);
    size_t end = record + Word(tex, record);
    Check(end <= tex.size() && end >= width * width * 4);
    if (width == 256)
        Check(Word(tex, record + 4) == 0x52474241 && Word(tex, record + 16) == 0x01000100);
    return end - width * width * 4;
}

void KeyboardLabels(Bytes &tex, const Bytes &prm, size_t handle)
{
    Blocks blocks = PrimitiveBlocks(prm);
    Block keys = blocks.at(handle);
    Check(keys.size >= 404 && Word(prm, keys.start) == 9 && Word(prm, keys.start + 364) == 9);
    size_t tiles[6];
    for (size_t i = 0; i < 6; ++i) {
        size_t tile = Word(prm, keys.start + 368 + i * 4);
        tiles[i] = Pixels(tex, Short(prm, blocks.at(tile).start + 4), 256);
    }
    std::map<char32_t, Glyph> glyphs;
    for (Block block : blocks) {
        size_t pos = block.start;
        if (block.size < 32 || Word(prm, pos) != 1 || Word(prm, pos + 4) != 8 || Word(prm, pos + 8) != 32)
            continue;
        size_t count = Word(prm, pos + 16);
        Range(prm, pos + 32, count * 20);
        for (size_t i = 0; i < count; ++i) {
            size_t p = pos + 32 + 20 * i;
            size_t page = Word(prm, p + 4);
            if (prm[p + 18] || page < 2048)
                continue;
            int x = prm[p + 8], y = prm[p + 9];
            glyphs[Word(prm, p)] = { Pixels(tex, page - 2048, 128), x, y, prm[p + 10] - x, prm[p + 11] - y };
        }
        break;
    }
    // The repository's C++03 formatter separates UTF-32 prefixes from their literals.
    // clang-format off
    std::u32string letters = U"1234567890abcdefghijklmnopqrstuvwxyz@._-[]$=?!#&*~:,àáâäåãæçèéêëìíîïñòóôöõøùúûüß";
    const char32_t *actions[] = { U"SHIFT", U"SPACE", U"DEL", U"DONE" };
    // clang-format on
    for (size_t i = 0; i < letters.size() + 4; ++i) {
        bool action = i >= letters.size();
        std::u32string label = action ? actions[i - letters.size()] : letters.substr(i, 1);
        int cx = action ? 92 : 165 + 54 * (i % 10);
        int cy = action ? 142 + 108 * (i - letters.size()) : 115 + 54 * (i / 10);
        int width = -2;
        for (char32_t c : label)
            width += glyphs.at(c).width + 2;
        int left = cx - width / 2;
        for (char32_t c : label) {
            Glyph g = glyphs.at(c);
            for (int row = 0; row < g.height; ++row) {
                int y = cy - g.height / 2 + row;
                for (int col = 0; col < g.width; ++col) {
                    int x = left + col;
                    Check(x >= 0 && x < 768 && y >= 0 && y < 512);
                    int alpha = tex.at(g.pixels + ((g.y + row) * 128 + g.x + col) * 4);
                    size_t pixel = tiles[y / 256 * 3 + x / 256] + (y % 256 * 256 + x % 256) * 4;
                    int grey = tex[pixel + 1];
                    tex[pixel + 1] = tex[pixel + 2] = tex[pixel + 3] = grey + (255 - grey) * alpha / 255;
                }
            }
            left += g.width + 2;
        }
    }
}

void Textures(Bytes &data)
{
    size_t table = Word(data, 0), extras = Word(data, 4);
    std::set<size_t> slots, lists;
    for (size_t i = 0; i < 2048; ++i) {
        slots.insert(Word(data, table + i * 4));
        lists.insert(Word(data, extras + i * 4));
    }
    Swap(data, 0, 12);
    Swap(data, table, data.size());
    for (size_t pos : slots) {
        if (!pos)
            continue;
        size_t levels = Word(data, pos + 20);
        std::string format(data.begin() + pos + 4, data.begin() + pos + 8);
        Swap(data, pos, pos + 36);
        size_t cursor = StringEnd(data, pos + 36);
        for (size_t i = 0; i < levels; ++i) {
            size_t size = Word(data, cursor);
            Swap(data, cursor, cursor + 4);
            cursor += 4;
            Range(data, cursor, size);
            if (format == "DXT1" || format == "DXT3" || format == "DXT5" || format == "U8V8")
                Swap(data, cursor, cursor + size, 2);
            else if (format == "RGBA")
                Swap(data, cursor, cursor + size);
            else
                Check(format == "I8  " || format == "PALN");
            cursor += size;
        }
        if (format == "PALN")
            Swap(data, cursor + 4, cursor + 4 + 4 * Little(data, cursor));
    }
    for (size_t pos : lists) {
        if (pos && pos < table)
            Swap(data, pos, pos + 4 + 4 * Word(data, pos));
    }
}

size_t Tree(Bytes &data, size_t pos, size_t size = 0)
{
    size_t objects = pos + Word(data, pos);
    Check(objects >= pos + 20 && objects <= data.size());
    if (!size) {
        size_t count = 0;
        for (size_t i = pos + 20; i + 6 <= objects; i += 6) {
            if (Short(data, i) != 0xcdcd || Word(data, i + 2) != 0xcdcdcdcd)
                count += (Short(data, i) >> 3) & 4095;
        }
        size = objects - pos + count * 16;
    }
    Check(pos + size >= objects);
    Swap(data, pos, pos + 20);
    Swap(data, pos + 20, objects, 2);
    return Records(data, objects, "I6H", (pos + size - objects) / 16);
}

void Collision(Bytes &data)
{
    size_t pos = 16;
    while (Word(data, pos) != UINT32_MAX) {
        size_t size = Word(data, pos);
        if (!size) {
            pos += 16;
            continue;
        }
        if (Word(data, pos + 20) || Word(data, pos + 24) || Word(data, pos + 28))
            break;
        Swap(data, pos, pos + 32);
        Tree(data, pos + 32, size);
        pos += 32 + ((size + 15) & ~size_t(15));
    }
    while (Word(data, pos) != UINT32_MAX) {
        size_t size = Word(data, pos);
        Check(size >= 52);
        Swap(data, pos, pos + 32);
        Tree(data, pos + 32, size - 32);
        pos += size;
    }
    Swap(data, pos, data.size());
}

// Some disc SExit normals point away from the portal, and some contain
// NaNs. Both NPC hearing and the mixer use these planes. Rebuild them
// from the intact corners in the same order as ZROOM::CalcExitNormal.
void SoundExitNormal(uint8 *exit)
{
    double a[3], b[3];
    for (int i = 0; i < 3; ++i) {
        const uint8 *p = exit + 44 + 4 * i;
        const double origin = PortReadF32LE(p);
        a[i] = PortReadF32LE(p + 12) - origin;
        b[i] = PortReadF32LE(p + 24) - origin;
    }
    const double n[] = {
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    };
    const double length = SDL_sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    Check(length > 0 && !SDL_isinf(length));
    for (int i = 0; i < 3; ++i)
        PortWriteF32LE(exit + 32 + 4 * i, static_cast<float>(n[i] / length));
}

void SoundGraph(Bytes &data)
{
    const size_t exits = Word(data, 0);
    Check(data.size() >= 20 && exits <= (data.size() - 20) / 92);
    size_t pos = 20 + exits * 92 + (Word(data, 4) + Word(data, 8)) * 12 +
        (Word(data, 12) + Word(data, 16)) * 4;
    Swap(data, 0, pos);
    for (size_t i = 0; i < exits; ++i)
        SoundExitNormal(data.data() + 20 + 92 * i);
    while (pos < data.size()) {
        pos = StringEnd(data, pos);
        Swap(data, pos, pos + 4);
        pos += 4;
    }
}

void Pathfinder(Bytes &data, const Bytes &raw, size_t start)
{
    size_t end = start + 4 + Little(raw, start);
    Restore(data, raw, start, end);
    // ZLink starts with three separate 16-bit fields (cost, destination
    // node and graph). A word swap would exchange the cost and node.
    const char *layouts[] = { "2H3I", "2H3I", "3I", "4BI6H", "12H6I", "3I4H", "5I", "3H2B2HI", "H", "2H", "4H", "H", "2H" };
    size_t pos = Records(data, start + 4, "14H", 1);
    for (size_t i = 0; i < SDL_arraysize(layouts); ++i)
        pos = Records(data, pos, layouts[i], Short(raw, start + 4 + i * 2));
    Check(pos == end);
}

void UnpackKeys(Bytes &data, const Bytes &raw, size_t start, size_t frames, bool quaternion)
{
    size_t offsets = Word(raw, start), times = Word(raw, start + 4), keys = Word(raw, start + 8);
    size_t bits = raw.at(offsets);
    Check(bits <= 24 && raw.at(times) <= 24 && frames > 0);
    size_t index = 0;
    if (frames > 1 && bits) {
        size_t last = (frames - 2) * bits;
        index = (Word(raw, offsets + 1 + last / 8) >> (32 - bits - last % 8)) & ((1u << bits) - 1);
    }
    Restore(data, raw, offsets, offsets + 1 + (bits * (frames - 1) + 7) / 8);
    Restore(data, raw, times, times + 1 + (raw[times] * index + 7) / 8);
    if (quaternion)
        Restore(data, raw, keys, keys + 8 * (index + 1), 4 * (index + 1));
}

size_t Chunks(Bytes &data, const Bytes &raw, size_t pos, unsigned depth = 0)
{
    Check(depth <= 16);
    size_t length = Little(raw, pos + 4), kind = length >> 30;
    size_t end = pos + (length & 0x3fffffff);
    size_t header = pos + (kind ? 16 : 8);
    if (kind == 1 || kind == 3) {
        size_t count = Little(raw, kind == 1 ? header - 4 : header);
        header += 4 * (count + (kind == 3));
    }
    Check(header <= end && end <= data.size());
    Restore(data, raw, pos, header);
    if (Word(raw, pos) == 0x04000800)
        Restore(data, raw, end - 8, end);
    if (Word(raw, pos) == 0x5359454b) {
        size_t frames = Word(raw, header);
        UnpackKeys(data, raw, header + 16, frames, true);
        UnpackKeys(data, raw, header + 28, frames, false);
    }
    if (kind >= 2) {
        size_t count = Little(raw, pos + 12);
        for (size_t i = 0; i < count; ++i)
            header = Chunks(data, raw, header, depth + 1);
    }
    return end;
}

void Physics(Bytes &data, const Bytes &raw, size_t start)
{
    size_t systems = Short(raw, start + 4);
    Check(Word(raw, start) == 0x46445804 && !Short(raw, start + 6));
    Restore(data, raw, start, start + 16);
    Swap(data, start + 4, start + 8, 2);
    size_t pos = start + 16;
    for (size_t i = 0; i < systems; ++i) {
        size_t count = Short(raw, pos + 2);
        Restore(data, raw, pos, pos + 2);
        size_t begin = pos + 2;
        pos += 4;
        for (size_t j = 0; j < count; ++j)
            pos += 8 + Short(raw, pos + 6) * 2;
        pos = (pos + 3) & ~size_t(3);
        Restore(data, raw, begin, pos, (pos - begin) / 2);
        pos += 8;
        size_t counts = pos + 20;
        pos = Records(data, pos, "3I2HI4HI", 1, &raw);
        for (const char *layout : { "6I", "2H3I", "I2H", "12I" }) {
            pos = Records(data, pos, layout, Short(raw, counts), &raw);
            counts += 2;
        }
    }
}

Bytes UnpackGeometry(const Bytes &packed)
{
    size_t size = Little(packed, 0);
    Check(size <= 64 * 1024 * 1024 && packed.size() >= 9);
    Bytes raw(size + 1);
    z_stream stream = {};
    stream.next_in = const_cast<uint8 *>(packed.data() + 9);
    stream.avail_in = packed.size() - 9;
    stream.next_out = raw.data();
    stream.avail_out = raw.size();
    Check(inflateInit2(&stream, -MAX_WBITS) == Z_OK);
    int status = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    Check(status == Z_STREAM_END && stream.total_out == size);
    raw.resize(size);
    return raw;
}

void DecodeGeometry(SXboxScene &scene, const Bytes &original)
{
    Bytes raw = UnpackGeometry(scene.geometry);
    Bytes data = raw;
    Bytes &buf = scene.buffer;
    Swap(data, 0, data.size());
    Swap(buf, 16, buf.size());
    size_t root = Word(raw, 0);
    Geometry geometry;
    size_t count = Word(raw, root);
    Range(raw, root + 4, count * 8);
    for (size_t i = 0; i < count; ++i) {
        size_t pos = (Word(raw, root + 4 + i * 8) & 0xffffff) * 4;
        Restore(data, raw, pos + 52, pos + 56);
        size_t type = Word(raw, pos + 20);
        geometry.types.push_back(type);
        if (type == 0x200464)
            Put(data, pos + 20, 0x200002);
        size_t name = Word(raw, pos);
        size_t end = StringEnd(original, name);
        const char *label = reinterpret_cast<const char *>(original.data() + name);
        if (!SDL_strncmp(label, "RightArrow#", 11) || !SDL_strncmp(label, "LeftArrow#", 10))
            geometry.menuArrows.insert(i + 2);
        if (!SDL_strcmp(label, "OnlineBackgroundKeyboardNormal"))
            geometry.keyboards.insert(i + 2);
        Restore(buf, original, name, end);
        size_t extra = Word(raw, pos + 32);
        if (extra)
            Chunks(buf, original, extra);
    }
    size_t material = Word(raw, 48);
    if (material && material != UINT32_MAX) {
        size_t names = material + Word(original, material + 16);
        size_t n = Word(original, names);
        for (size_t i = 0; i < n; ++i) {
            size_t name = material + Word(original, names + 4 + i * 4);
            Restore(buf, original, name, StringEnd(original, name));
        }
    }
    size_t excluded = Word(raw, 68);
    if (excluded && excluded != UINT32_MAX) {
        size_t end = excluded + 4;
        size_t n = Word(original, excluded);
        for (size_t i = 0; i < n; ++i)
            end += 1 + original.at(end);
        Restore(buf, original, excluded + 4, end);
    }
    size_t physics = Word(raw, 56);
    if (physics != UINT32_MAX)
        Physics(buf, original, physics);
    size_t types = Word(raw, 16);
    size_t n = Word(raw, types);
    for (size_t i = 0; i < n; ++i) {
        size_t pos = types + 4 + 12 * i;
        if (Word(raw, pos) == 0x200464)
            Put(data, pos, 0x200002);
    }
    size_t pathfinder = Word(raw, 52);
    if (pathfinder)
        Pathfinder(data, raw, pathfinder);
    uLongf length = compressBound(data.size());
    scene.geometry.resize(length + 7);
    Check(compress2(scene.geometry.data() + 7, &length, data.data(), data.size(), 1) == Z_OK);
    scene.geometry.resize(length + 7);
    Put(scene.geometry, 0, data.size());
    Put(scene.geometry, 4, scene.geometry.size());
    scene.geometry.at(8) = 0;
    Properties(scene, geometry, original);
}

void Font(Bytes &data, const Bytes &raw, size_t pos, size_t size, bool halfSize)
{
    size_t count = Word(raw, pos + 16), pairs = Word(raw, pos + 24);
    Check(count <= (size - 32) / 20 && pairs <= (size - 32 - count * 20) / 8);
    if (halfSize) {
        Put(data, pos + 8, Word(raw, pos + 8) / 2);
        Put(data, pos + 20, (Word(raw, pos + 20) + 1) / 2);
    }
    pos += 32;
    // Half of v, rounded up.
    auto half = [](int v) { return v >= 0 ? (v + 1) / 2 : -(-v / 2); };
    for (size_t i = 0; i < count; ++i, pos += 20) {
        Restore(data, raw, pos + 8, pos + 20);
        // The last byte is padding (0xcd on the disc); a halved glyph's
        // records which of its halved values lost half a unit
        // (XBOX_GLYPH_HALF_*, xbox360.h), so the text can be placed exactly.
        data[pos + 19] = 0;
        if (!halfSize)
            continue;
        // Each glyph's edges are halved, not its start and size apart: a
        // glyph starting on an odd unit had its bottom (start + size) rounded
        // one unit lower than one starting on an even unit, and the letters of
        // a word sat up and down a unit off the line.
        uint8_t halves = XBOX_GLYPH_HALF_MARK;
        for (size_t a = 0; a < 2; ++a) {
            const int size = raw[pos + 12 + a];
            const int start = static_cast<signed char>(raw[pos + 14 + a]);
            const int advance = static_cast<signed char>(raw[pos + 16 + a]);
            const int first = half(start);
            data[pos + 12 + a] = static_cast<uint8_t>(half(start + size) - first);
            data[pos + 14 + a] = static_cast<uint8_t>(first);
            data[pos + 16 + a] = static_cast<uint8_t>(half(advance));
            if (start & 1)
                halves |= a ? XBOX_GLYPH_HALF_START_Y : XBOX_GLYPH_HALF_START_X;
            if ((start + size) & 1)
                halves |= a ? XBOX_GLYPH_HALF_END_Y : XBOX_GLYPH_HALF_END_X;
            if (advance & 1)
                halves |= a ? XBOX_GLYPH_HALF_ADVANCE_Y : XBOX_GLYPH_HALF_ADVANCE_X;
        }
        data[pos + 19] = halves;
    }
    for (size_t i = 0; halfSize && i < pairs; ++i, pos += 8) {
        int32 adjust = static_cast<int32>(Word(raw, pos + 4));
        Put(data, pos + 4, adjust >> 1);
    }
}

void Bones(Bytes &data, const Bytes &raw, const Blocks &blocks, size_t pos)
{
    size_t count = Word(raw, pos);
    Restore(data, raw, pos + 56, pos + 72, 8);
    for (size_t i : { 5, 8, 9, 10, 13 }) {
        size_t handle = Word(raw, pos + i * 4);
        if (handle) {
            Block b = blocks.at(handle);
            Restore(data, raw, b.start, b.start + b.size, i == 9 || i == 10 ? b.size / 2 : 0);
        }
    }
    size_t constraints = Word(raw, pos + 28);
    if (constraints) {
        Block b = blocks.at(constraints);
        size_t p = b.start + 4;
        size_t n = Word(raw, b.start);
        for (size_t i = 0; i < n; ++i) {
            Check(p + 16 <= b.start + b.size && raw.at(p + 1) >= 16);
            Restore(data, raw, p, p + 16);
            p += raw[p + 1];
        }
    }
    Block b = blocks.at(Word(raw, pos + 4));
    Check(count * 64 <= b.size);
    for (size_t p = b.start; p < b.start + count * 64; p += 64)
        Restore(data, raw, p + 28, p + 64);
}

void Cloth(Bytes &data, const Bytes &raw, Block b, size_t visible)
{
    size_t particles = Word(raw, b.start + 12);
    size_t first = b.start + 28 + Word(raw, b.start + 8) * 8 + particles * 20;
    size_t indices = first + Word(raw, b.start + 16) * 16;
    size_t end = indices + Word(raw, b.start + 20) * 2 + Word(raw, b.start + 24) * 6;
    size_t positions = (end + 3) & ~size_t(3);
    Check(positions <= b.start + b.size && visible <= (b.start + b.size - positions) / (16 + particles * 24));
    for (size_t p = first; p < indices; p += 16)
        Restore(data, raw, p, p + 4, 2);
    Restore(data, raw, indices, end, (end - indices) / 2);
    for (size_t p = positions; p < positions + visible * 16; p += 16)
        Restore(data, raw, p, p + 4);
}

void Pictures(Bytes &data, const Blocks &blocks, const SXboxScene &scene)
{
    for (const auto &picture : scene.pictureScaleY) {
        Block b = blocks.at(picture.first);
        const float scaleY = picture.second;
        size_t count = LittleShort(data, b.start);
        Check(4 + 40 * count <= b.size);
        Range(data, b.start, 4 + 40 * count);
        for (size_t pos = b.start + 4; pos < b.start + 4 + 40 * count; pos += 40) {
            for (size_t field : { 0, 4, 28, 32 }) {
                uint8 *p = data.data() + pos + field;
                PortWriteF32LE(p, PortReadF32LE(p) * (field == 4 || field == 32 ? scaleY : 0.5f));
            }
        }
    }
}

void PostFilters(Bytes &data, const Bytes &raw, const Blocks &blocks, const SXboxScene &scene)
{
    if (scene.palettes) {
        Block b = blocks.at(scene.palettes);
        Restore(data, raw, b.start, b.start + b.size, Short(raw, b.start) / 2);
    }
    // The inventory and cutscenes select filters from a count-prefixed list of handles.
    auto filters = scene.filters;
    for (size_t handle : scene.filterCollections) {
        Block b = blocks.at(handle);
        Check(b.size >= 4);
        size_t count = Word(raw, b.start);
        Check(count <= (b.size - 4) / 4);
        for (size_t i = 0; i < count; ++i)
            filters.insert(Word(raw, b.start + 4 + 4 * i));
    }
    if (scene.boxes) {
        Block b = blocks.at(scene.boxes);
        for (size_t p = b.start; p + 72 <= b.start + b.size; p += 72) {
            Restore(data, raw, p + 56, p + 60);
            filters.insert(Word(raw, p + 48));
        }
    }
    // ZPostFilterData ends in 37 uint16 palette indices and a padding halfword.
    // The initial 32-bit swap reverses adjacent indices across the RGB channels.
    for (size_t handle : filters) {
        if (!handle)
            continue;
        Block b = blocks.at(handle);
        if (b.size == 176)
            Restore(data, raw, b.start + 100, b.start + 176, 38);
    }
    // An animated filter, such as the one that plays when 47 dies, holds eight
    // lists of frames. In four kinds of frame, uint16 palette indices follow the
    // floats. The frame number 0xffffffff ends a list.
    constexpr struct {
        size_t size, palettes;
    } frames[] = { { 24, 4 }, { 24, 4 }, { 12, 8 }, { 52, 32 }, { 36, 16 } };
    std::set<size_t> lists; // two animations can share a list
    for (size_t handle : scene.filterAnims) {
        Block b = blocks.at(handle);
        Check(b.size >= 32);
        for (size_t i = 0; i < SDL_arraysize(frames); ++i) {
            size_t list = Word(raw, b.start + 4 * i);
            if (!list || !lists.insert(list).second)
                continue;
            Block f = blocks.at(list);
            for (size_t p = f.start; p + frames[i].size <= f.start + f.size && Word(raw, p) != UINT32_MAX; p += frames[i].size)
                Restore(data, raw, p + frames[i].palettes, p + frames[i].size, (frames[i].size - frames[i].palettes) / 2);
        }
    }
}

// EncodeScatter reads a byte grid interleaved with 32-bit positions. Swapping
// the dimensions as a word can turn a valid field into an empty one, leaving
// ZScatterObj to read its bounds from an ordinary mesh header.
void Scatter(Bytes &data, const Bytes &raw, const Blocks &blocks, size_t handle)
{
    Block field = blocks.at(handle);
    Check(field.size == 128);
    size_t grid = field.start + 40;
    Restore(data, raw, grid, grid + 4);
    size_t count = (raw[grid] + 1) * (raw[grid + 1] + 1);
    Block vertices = blocks.at(handle + 1);
    Check(count * 20 <= vertices.size);
    for (size_t p = vertices.start; p < vertices.start + count * 20; p += 20)
        Restore(data, raw, p, p + 8); // tile, size, RGB, padding
    Block distribution = blocks.at(Word(raw, field.start + 52));
    Check(Word(raw, field.start + 56) <= distribution.size);
    Restore(data, raw, distribution.start, distribution.start + distribution.size);
}

void Primitives(Bytes &data, const SXboxScene &scene)
{
    Bytes raw = data;
    Blocks blocks = PrimitiveBlocks(raw);
    Swap(data, 0, data.size());
    for (auto pair : scene.cloth)
        Cloth(data, raw, blocks.at(pair.second), pair.first);
    Pictures(data, blocks, scene);
    PostFilters(data, raw, blocks, scene);
    std::set<size_t> indices, objects;
    for (size_t i = 1; i < blocks.size(); ++i) {
        size_t pos = blocks[i].start, size = blocks[i].size;
        if (!size)
            continue;
        if (size == 64 && Word(raw, pos) == 0x00010007) {
            Put(data, pos, 0x00070100);
            size_t flags = Word(raw, pos + 12), props = Word(raw, pos + 16);
            if ((flags & 1) && props) {
                size_t bone = Word(raw, blocks.at(props).start + 4);
                if (bone)
                    Bones(data, raw, blocks, blocks.at(bone).start);
            }
            size_t count = Word(raw, pos + 20);
            Block mesh = blocks.at(Word(raw, pos + 24));
            Check(count * 4 <= mesh.size);
            for (size_t j = 0; j < count; ++j)
                objects.insert(Word(raw, mesh.start + j * 4));
        } else if ((size == 48 || size == 64 || size == 80) && Word(raw, pos) == 12 &&
            !Word(raw, pos + 4) && !Word(raw, pos + 8)) {
            Put(data, pos, 0x000c0000);
            if (raw[pos + 12] == 3 || raw[pos + 12] == 4)
                Restore(data, raw, pos + 36, pos + 40);
            Restore(data, raw, pos + 12, pos + 16);
            Swap(data, pos + 14, pos + 16, 2);
        } else if (size == 32 && Short(raw, pos + 2) == 2 && Word(raw, pos + 12) >= 1 && Word(raw, pos + 12) < 8) {
            Restore(data, raw, pos, pos + 8);
            Swap(data, pos + 2, pos + 8, 2);
        } else if (size > 32 && Word(raw, pos) == 1 && Word(raw, pos + 4) == 8) {
            size_t points = Word(raw, pos + 8);
            bool hud = points == 28 || points == 32 || points == 40;
            // Newspaper type is authored at page resolution. Its packed
            // glyph bytes still need restoring after the word swap.
            if (hud || (scene.newspaper && (points == 12 || points == 14 || points == 24 || points == 58)))
                Font(data, raw, pos, size, hud);
        } else if (size >= 24 && !SDL_memcmp(raw.data() + pos, "<Loader_Sequence_Script>", 24)) {
            Restore(data, raw, pos, pos + size);
        }
    }
    for (size_t handle : objects) {
        size_t pos = blocks.at(handle).start;
        Restore(data, raw, pos, pos + 4);
        Swap(data, pos + 2, pos + 4, 2);
        Restore(data, raw, pos + 12, pos + 20);
        Swap(data, pos + 16, pos + 20, 2);
        if (Short(raw, pos + 2) == 9)
            Scatter(data, raw, blocks, handle);
        if (Short(raw, pos + 2) != 8)
            continue;
        if (raw[pos + 12] == 1)
            Restore(data, raw, pos + 48, pos + 52, 2);
        size_t meshes = blocks.at(Word(raw, pos + 40)).start;
        size_t mesh = blocks.at(Word(raw, meshes)).start;
        indices.insert(Word(raw, mesh + 12));
    }
    for (size_t handle : indices) {
        Block b = blocks.at(handle);
        Restore(data, raw, b.start, b.start + b.size, b.size / 2);
    }
}

// LOC folder offsets are little-endian on both platforms. Only the sound
// references in the leaf payloads need conversion. Scripts can wait for
// speech to finish, so a missing reference also changes NPC timing.
void LocaleSounds(Bytes &data, size_t pos, size_t end, unsigned depth)
{
    Check(depth <= 32 && pos < end);
    size_t count = data.at(pos++);
    if (!count)
        return;
    size_t base = pos + 4 * (count - 1);
    Check(base <= end);
    size_t start = base;
    for (size_t i = 0; i < count; ++i) {
        size_t offset = i + 1 == count ? end - base : Little(data, pos + 4 * i);
        Check(offset <= end - base);
        size_t limit = base + offset;
        Check(start <= limit);
        if (start == limit)
            continue; // repeated offsets share one entry
        size_t p = start;
        auto skipString = [&]() {
            auto nul = std::find(data.begin() + p, data.begin() + limit, 0);
            Check(nul != data.begin() + limit);
            p = nul - data.begin() + 1;
        };
        skipString(); // key
        Check(p < limit);
        uint8 mask = data[p++];
        if (mask & 0x10) {
            LocaleSounds(data, p, limit, depth + 1);
        } else if (mask & 0x20) {
            if (mask & 1)
                skipString();
            if (mask & 2)
                skipString();
            Check(limit - p >= 4);
            Swap(data, p, p + 4);
        }
        start = limit;
    }
}

// SSoundDataInfo has a separate table for each controller type. The bulk
// word swap handles floats and indices, but reverses byte flags and exchanges
// adjacent shorts (notably RandomLoop's probability and settings).
void SoundControllers(Bytes &data, const Bytes &raw, size_t info)
{
    for (size_t kind : { 16, 19, 25, 27, 28, 30 }) {
        size_t descriptor = info + 0xd4 + kind * 8;
        size_t count = Word(raw, descriptor);
        size_t table = Word(raw, descriptor + 4);
        for (size_t i = 0; i < count; ++i) {
            size_t pos = Word(raw, table + i * 4);
            Check(Word(raw, pos) == kind);
            switch (kind) {
            case 16: // ActivateUponActorsState: comparison, count, state
            case 30: // RoomControlled: outside
                Restore(data, raw, pos + 4, pos + 8);
                break;
            case 19: // GroupModifier: fade volume, fade pitch
                Restore(data, raw, pos + 32, pos + 36);
                break;
            case 25: // RandomPlay
            case 28: // RandomStartOffset (chance followed by padding)
                Restore(data, raw, pos + 12, pos + 16, kind == 25 ? 2 : 1);
                break;
            case 27: // RandomLoop: loop bounds, two floats, probability, settings
                Restore(data, raw, pos + 4, pos + 8);
                Restore(data, raw, pos + 16, pos + 20, 2);
                break;
            }
        }
    }
}

void Sounds(Bytes &data)
{
    Bytes raw = data;
    size_t info = Word(raw, 0);
    Swap(data, 0, 8);
    Swap(data, 32, data.size());
    SoundControllers(data, raw, info);
    for (size_t kind = 0; kind < 25; ++kind) {
        size_t count = Word(raw, info + 12 + kind * 4);
        size_t table = Word(raw, info + 112 + kind * 4);
        for (size_t i = 0; i < count; ++i) {
            size_t pos = Word(raw, table + i * 4);
            Restore(data, raw, pos + 4, pos + 8);
            Restore(data, raw, pos + 12, pos + 16, 1);
            if (kind == 1) {
                Restore(data, raw, pos + 28, pos + 44, 5);
            } else if (kind == 2 || kind == 3 || kind == 5 || kind == 23) {
                Restore(data, raw, pos + 24, pos + 28, 2);
                if (kind == 3)
                    Restore(data, raw, pos + 28, pos + 32);
                if (kind == 23) {
                    for (size_t offset : { 32, 44, 56, 68 })
                        Restore(data, raw, pos + offset, pos + offset + 4, offset == 32 ? 2 : 1);
                    Restore(data, raw, pos + 72, pos + 76);
                    size_t name = Word(raw, pos + 60);
                    Restore(data, raw, name, StringEnd(raw, name));
                }
            }
        }
    }
}

Bytes ReadRaw(const SZipArchive *archive, int32 index)
{
    Check(index >= 0);
    size_t size = ZipArchiveSize(archive, index);
    Bytes result(size + 1);
    Check(size && ZipArchiveReadInto(archive, index, result.data(), result.size()));
    result.resize(size);
    return result;
}

void *Copy(const Bytes &data, size_t *size)
{
    uint8 *out = static_cast<uint8 *>(SDL_malloc(data.size() + 1));
    if (!out)
        return nullptr;
    SDL_memcpy(out, data.data(), data.size());
    out[data.size()] = 0;
    if (size)
        *size = data.size();
    return out;
}

void LoadScene(const SZipArchive *archive, SXboxScene &scene)
{
    int32 gms = ZipArchiveFindSuffix(archive, ".gms");
    if (gms < 0)
        return;
    scene.postMission = PortEndsWithNoCase(ZipArchiveName(archive, gms), "_postmission.gms");
    scene.newspaper = PortEndsWithNoCase(ZipArchiveName(archive, gms), "_news.gms");
    scene.geometry = ReadRaw(archive, gms);
    scene.properties = ReadRaw(archive, ZipArchiveFindSuffix(archive, ".prp"));
    scene.buffer = ReadRaw(archive, ZipArchiveFindSuffix(archive, ".buf"));
    Bytes raw = scene.buffer;
    DecodeGeometry(scene, raw);
}

}

bool Xbox360SceneMember(const char *name)
{
    const char *ext = SDL_strrchr(name, '.');
    if (!ext)
        return false;
    for (const char *type : { ".gms", ".prp", ".buf", ".prm", ".tex", ".anm", ".mat", ".oct", ".sgp", ".rmi", ".rmc", ".snd", ".loc" }) {
        if (!SDL_strcasecmp(ext, type))
            return true;
    }
    return false;
}

void *Xbox360Read(const SZipArchive *archive, SXboxScene **scene, uint32 index, size_t *size)
{
    const char *name = ZipArchiveName(archive, index);
    const char *ext = SDL_strrchr(name, '.');
    try {
        bool gms = !SDL_strcasecmp(ext, ".gms"), prp = !SDL_strcasecmp(ext, ".prp"), buf = !SDL_strcasecmp(ext, ".buf");
        bool prm = !SDL_strcasecmp(ext, ".prm"), tex = !SDL_strcasecmp(ext, ".tex");
        if ((gms || prp || buf || prm || tex) && !*scene) {
            *scene = new SXboxScene;
            LoadScene(archive, **scene);
        }
        if (gms || prp || buf) {
            Check(!(*scene)->geometry.empty());
            return Copy(gms ? (*scene)->geometry : prp ? (*scene)->properties
                                                       : (*scene)->buffer,
                size);
        }
        Bytes data = ReadRaw(archive, index);
        if (prm)
            Primitives(data, **scene);
        else if (tex) {
            if ((*scene)->keyboard)
                KeyboardLabels(data, ReadRaw(archive, ZipArchiveFindSuffix(archive, ".prm")), (*scene)->keyboard);
            Textures(data);
        } else if (!SDL_strcasecmp(ext, ".anm"))
            Animations(data);
        else if (!SDL_strcasecmp(ext, ".mat"))
            Materials(data);
        else if (!SDL_strcasecmp(ext, ".oct"))
            Collision(data);
        else if (!SDL_strcasecmp(ext, ".sgp"))
            SoundGraph(data);
        else if (!SDL_strcasecmp(ext, ".rmi") || !SDL_strcasecmp(ext, ".rmc"))
            Swap(data, Tree(data, 0), data.size());
        else if (!SDL_strcasecmp(ext, ".snd"))
            Sounds(data);
        else if (!SDL_strcasecmp(ext, ".loc"))
            LocaleSounds(data, 0, data.size(), 0);
        return Copy(data, size);
    } catch (...) {
        Xbox360Close(*scene);
        *scene = nullptr;
        SDL_Log("Xbox 360: cannot read %s", name);
        return nullptr;
    }
}

void Xbox360Close(SXboxScene *scene)
{
    delete scene;
}
