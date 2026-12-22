// The surface images of custom levels (worldtextures.cpp): how close their
// blocks come to the picture, the images that stay uncompressed, and the cache
// files, damaged ones included. usage: world_texture_test <scratch folder>
#include "engine/mods/_sdl/worldtextures.h"
#include "engine/drawing/old/_sdl/texturemipsdl.h"
#include <SDL3/SDL.h>
#include <bc7decomp.h>
#include <cmath>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

// The game's heap has one owner at a time, so no worker may use new.
void *operator new(size_t size) {
    if (!SDL_IsMainThread())
        std::abort();
    void *memory = std::malloc(size ? size : 1);
    if (!memory)
        throw std::bad_alloc();
    return memory;
}
void operator delete(void *memory) noexcept {
    std::free(memory);
}
void operator delete(void *memory, size_t) noexcept {
    std::free(memory);
}

namespace {
typedef std::vector<uint8> Bytes;
std::string folder, lastLog;
int failures;

void check(bool ok, const char *what) {
    if (!ok) {
        SDL_Log("FAILED: %s (%s)", what, SDL_GetError());
        ++failures;
    }
}

void SDLCALL Log(void *, int, SDL_LogPriority, const char *message) {
    if (SDL_IsMainThread())
        lastLog = message;
    std::printf("%s\n", message);
}

bool Go(int percent) {
    check(percent >= 30 && percent <= 55, "progress in range");
    return true;
}
bool Stop(int) {
    return false;
}

struct Picture {
    uint32 w, h, use;
    Bytes rgba, png;
    Picture(uint32 w, uint32 h, uint32 use, bool holes = false) : w(w), h(h), use(use), rgba(w * h * 4) {
        uint32 noise = w * 31 + h;
        for (uint32 y = 0; y < h; ++y)
            for (uint32 x = 0; x < w; ++x) {
                uint8 *p = &rgba[(y * w + x) * 4];
                noise = noise * 1664525 + 1013904223;
                const float a = std::sin(x * .13f) * std::cos(y * .09f), b = std::sin((x + 2 * y) * .01f);
                if (use == WORLD_IMAGE_NORMAL) {
                    const float n[3] = { a * .6f, b * .5f, 1 }, l = std::sqrt(n[0] * n[0] + n[1] * n[1] + 1);
                    for (int k = 0; k < 3; ++k)
                        p[k] = uint8((n[k] / l + 1) * 127.5f + .5f);
                } else {
                    p[0] = uint8(128 + 80 * a + (noise >> 24) % 8);
                    p[1] = uint8(110 + 60 * a + 30 * b);
                    p[2] = uint8(90 + 50 * b);
                }
                p[3] = holes && a > .3f ? 0 : 255;
            }
        SDL_Surface *surface = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, rgba.data(), w * 4);
        SDL_IOStream *out = SDL_IOFromDynamicMem();
        check(SDL_SavePNG_IO(surface, out, false), "write a PNG");
        png.resize(size_t(SDL_GetIOSize(out)));
        SDL_SeekIO(out, 0, SDL_IO_SEEK_SET);
        SDL_ReadIO(out, png.data(), png.size());
        SDL_CloseIO(out);
        SDL_DestroySurface(surface);
    }
};

struct Set {
    std::vector<SWorldImage> images;
    explicit Set(const std::vector<Picture> &pictures) {
        for (auto &p : pictures) {
            SWorldImage im = {};
            TextureMipLayout(p.w, p.h, &im.layout);
            im.png = p.png.data();
            im.pngBytes = p.png.size();
            im.use = p.use;
            images.push_back(im);
        }
    }
    ~Set() {
        for (auto &im : images)
            SDL_free(im.pixels);
    }
    Set(const Set &) = delete;
    bool prepare(bool (*progress)(int) = Go) {
        return WorldTexturesPrepare(images.data(), images.size(), progress, 30, 55);
    }
    Bytes levels(size_t i) const {
        return images[i].pixels ? Bytes(images[i].pixels, images[i].pixels + images[i].layout.lSize) : Bytes();
    }
};

bool FromCache(int count) {
    char text[64];
    SDL_snprintf(text, sizeof(text), ", %d of them from the texture cache", count);
    return lastLog.find(text) != std::string::npos;
}

// A BC4 block: two values and 3-bit steps between them.
void Bc4(const uint8 *block, uint8 *out) {
    uint64 bits = 0;
    for (int i = 0; i < 6; ++i)
        bits |= uint64(block[2 + i]) << 8 * i;
    for (int i = 0; i < 16; ++i) {
        const int k = bits >> 3 * i & 7, a = block[0], b = block[1];
        out[i * 4] = uint8(k == 0 ? a : k == 1 ? b
                : a > b                        ? ((8 - k) * a + (k - 1) * b + 3) / 7
                : k < 6                        ? ((6 - k) * a + (k - 1) * b + 2) / 5
                : k == 6                       ? 0
                                               : 255);
    }
}

// The level as the shader sees it, RGBA8, with the third axis of a normal rebuilt.
Bytes Texels(const SWorldImage &im, uint32 level) {
    const uint32 w = im.layout.LevelWidth[level], h = im.layout.LevelHeight[level], across = (w + 3) / 4;
    Bytes out(w * h * 4);
    for (uint32 y = 0; y < h; y += 4)
        for (uint32 x = 0; x < w; x += 4) {
            const uint8 *block = im.pixels + im.layout.LevelOffset[level] + (y / 4 * across + x / 4) * 16;
            uint8 texels[64] = {};
            if (im.layout.lCodec == TEXTURE_CODEC_BC7) {
                check(bc7decomp::unpack_bc7(block, reinterpret_cast<bc7decomp::color_rgba *>(texels)), "valid block");
            } else {
                Bc4(block, texels);
                Bc4(block + 8, texels + 1);
                for (int i = 0; i < 16; ++i) {
                    const float a = texels[i * 4] / 127.5f - 1, b = texels[i * 4 + 1] / 127.5f - 1;
                    texels[i * 4 + 2] = uint8((std::sqrt(std::max(0.0f, 1 - a * a - b * b)) + 1) * 127.5f + .5f);
                    texels[i * 4 + 3] = 255;
                }
            }
            for (uint32 i = 0; i < 16; ++i)
                if (x + i % 4 < w && y + i / 4 < h)
                    SDL_memcpy(&out[((y + i / 4) * w + x + i % 4) * 4], texels + i * 4, 4);
        }
    return out;
}

double Error(const Bytes &a, const uint8 *b) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i)
        sum += (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(sum / a.size());
}

std::vector<std::string> Files() {
    int count = 0;
    std::vector<std::string> names;
    char **found = SDL_GlobDirectory(folder.c_str(), "*", 0, &count);
    for (int i = 0; found && i < count; ++i)
        names.push_back(folder + "/" + found[i]);
    SDL_free(found);
    return names;
}

Bytes Read(const std::string &path) {
    size_t size = 0;
    uint8 *data = static_cast<uint8 *>(SDL_LoadFile(path.c_str(), &size));
    Bytes out(data, data + size);
    SDL_free(data);
    return out;
}

void Clear() {
    for (auto &path : Files())
        SDL_RemovePath(path.c_str());
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    SDL_SetLogOutputFunction(Log, nullptr);
    folder = argv[1];
    SDL_CreateDirectory(folder.c_str());
    Clear();

    // Sizes with and without small levels, that only BC can or cannot have.
    std::vector<Picture> pictures;
    pictures.emplace_back(256, 128, WORLD_IMAGE_COLOR);
    pictures.emplace_back(128, 256, WORLD_IMAGE_NORMAL);
    pictures.emplace_back(64, 64, WORLD_IMAGE_COLOR, true);
    pictures.emplace_back(4, 4, WORLD_IMAGE_COLOR);
    pictures.emplace_back(12, 1024, WORLD_IMAGE_NORMAL);
    const size_t blocks = pictures.size();
    pictures.emplace_back(101, 67, WORLD_IMAGE_COLOR);
    pictures.emplace_back(66, 64, WORLD_IMAGE_NORMAL);
    pictures.emplace_back(2, 2, WORLD_IMAGE_COLOR);
    pictures.emplace_back(1, 1, WORLD_IMAGE_COLOR);
    pictures.emplace_back(64, 64, WORLD_IMAGE_LIGHT);

    // Uncompressed, as on a GPU without BC: every level a box filter of the last.
    WorldTexturesSetup(false, false, folder.c_str());
    Set plain(pictures);
    check(plain.prepare(), "prepare without BC");
    check(Files().empty(), "nothing cached without BC");
    for (size_t i = 0; i < pictures.size(); ++i) {
        STextureImageSDL layout = {};
        Bytes expected(TextureMipLayout(pictures[i].w, pictures[i].h, &layout));
        SDL_memcpy(expected.data(), pictures[i].rgba.data(), pictures[i].rgba.size());
        TextureBuildMips(expected.data(), &layout, false);
        check(plain.levels(i) == expected && !SDL_memcmp(&layout, &plain.images[i].layout, sizeof(layout)), "RGBA8 levels");
    }

    WorldTexturesSetup(true, true, folder.c_str());
    Set first(pictures);
    check(first.prepare() && FromCache(0), "compress");
    check(Files().size() == blocks, "one file for each compressed image");
    for (size_t i = 0; i < pictures.size(); ++i) {
        const SWorldImage &im = first.images[i], &source = plain.images[i];
        if (i >= blocks) {
            check(im.layout.lCodec == TEXTURE_CODEC_RGBA8 && first.levels(i) == plain.levels(i), "left uncompressed");
            continue;
        }
        const bool normal = pictures[i].use == WORLD_IMAGE_NORMAL;
        check(im.layout.lCodec == uint32(normal ? TEXTURE_CODEC_BC5 : TEXTURE_CODEC_BC7), "codec");
        uint32 size = 0;
        for (uint32 level = 0; level < source.layout.lLevels; ++level)
            size += (source.layout.LevelWidth[level] + 3) / 4 * ((source.layout.LevelHeight[level] + 3) / 4) * 16;
        check(im.layout.lLevels == source.layout.lLevels && im.layout.lSize == size, "levels");
        for (uint32 level = 0; level < im.layout.lLevels; ++level) {
            // Averaged normals are shorter than 1, and the shader's are not.
            // The smallest levels, and the picture with holes, are all edges.
            if (level > 3 || (normal && level > 1) || (i == 2 && level > 0))
                break;
            const double error = Error(Texels(im, level), source.pixels + source.layout.LevelOffset[level]);
            check(error < (level < 2 ? 1.5 : 3.5), "close to the picture");
        }
    }

    // BC5 alone, and BC7 for every kind when there is no BC5.
    for (int only = 0; only < 2; ++only) {
        WorldTexturesSetup(only == 0, only == 1, "");
        Set some(pictures);
        check(some.prepare(), "prepare with one codec");
        check(some.images[0].layout.lCodec == uint32(only ? TEXTURE_CODEC_RGBA8 : TEXTURE_CODEC_BC7), "color codec");
        check(some.images[1].layout.lCodec == uint32(only ? TEXTURE_CODEC_BC5 : TEXTURE_CODEC_BC7), "normal codec");
    }

    WorldTexturesSetup(true, true, folder.c_str());
    auto again = [&](int cached, const char *what) {
        Set set(pictures);
        bool same = set.prepare() && FromCache(cached);
        for (size_t i = 0; i < pictures.size(); ++i)
            same = same && set.levels(i) == first.levels(i);
        check(same, what);
    };
    again(blocks, "read back from the cache");
    // Damage each file in a way of its own: all but the last are made again.
    const auto files = Files();
    std::vector<Bytes> good;
    for (auto &path : files)
        good.push_back(Read(path));
    for (int round = 0; round < 3; ++round) {
        for (size_t i = 0; i + 1 < files.size(); ++i) {
            Bytes bad = good[i];
            switch ((i + round) % 6) {
            case 0:
                bad.clear();
                break;
            case 1:
                bad.resize(bad.size() / 2);
                break;
            case 2:
                bad.back() ^= 1;
                break;
            case 3:
                bad[24] ^= 4;
                break;
            case 4:
                bad.push_back(0);
                break;
            case 5:
                SDL_memset(bad.data(), 0xff, bad.size());
                break;
            }
            check(SDL_SaveFile(files[i].c_str(), bad.data(), bad.size()), "damage a file");
        }
        again(1, "damaged files made again");
        for (size_t i = 0; i < files.size(); ++i)
            check(Read(files[i]) == good[i], "file repaired");
        check(Files().size() == blocks, "no partial files left");
    }
    again(blocks, "read the repaired files");
    // Images that come with their levels stay as they are, also on their own.
    const std::vector<Picture> none;
    for (int alone = 0; alone < 2; ++alone) {
        Set set(alone ? none : pictures);
        const Bytes ready(64 * 64 * 4, 77);
        SWorldImage im = {};
        TextureMipLayout(64, 64, &im.layout);
        im.layout.lLevels = 1;
        im.layout.lSize = ready.size();
        im.pixels = static_cast<uint8 *>(SDL_malloc(ready.size()));
        SDL_memcpy(im.pixels, ready.data(), ready.size());
        set.images.insert(set.images.begin(), im);
        check(set.prepare() && FromCache(alone ? 0 : blocks), "prepare with a finished image");
        check(set.images[0].pixels == im.pixels && set.levels(0) == ready && set.images[0].layout.lCodec == TEXTURE_CODEC_RGBA8,
            "a finished image is left alone");
        for (size_t i = 1; i < set.images.size(); ++i)
            check(set.levels(i) == first.levels(i - 1), "the others beside a finished image");
    }
    // A folder that cannot be made costs only the cache.
    WorldTexturesSetup(true, true, (files[0] + "/under a file").c_str());
    again(0, "prepare without a usable folder");

    WorldTexturesSetup(true, true, folder.c_str());
    Clear();
    std::vector<Picture> broken = pictures;
    broken[2].png.resize(60);
    Set bad(broken);
    check(!bad.prepare() && SDL_strstr(SDL_GetError(), "PNG"), "a damaged PNG is an error");
    broken = pictures;
    broken[1].png[19] = 7; // the header's width
    Set wrong(broken);
    check(!wrong.prepare(), "a PNG of another size is an error");
    std::vector<Picture> many(40, Picture(512, 512, WORLD_IMAGE_COLOR));
    Set cancelled(many);
    const uint64 start = SDL_GetTicks();
    check(!cancelled.prepare(Stop) && SDL_strstr(SDL_GetError(), "cancelled"), "cancel");
    SDL_Log("cancelled in %u ms", unsigned(SDL_GetTicks() - start));
    Clear();
    SDL_Log(failures ? "%d FAILED" : "surface textures: all passed", failures);
    return failures != 0;
}
