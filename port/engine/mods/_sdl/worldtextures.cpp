#include "engine/mods/_sdl/worldtextures.h"
#include "engine/drawing/old/_sdl/texturemipsdl.h"
#include <bc7enc.h>

// Everything here is allocated with SDL_malloc: the game's new and delete
// belong to one thread at a time.
namespace {
enum {
    CACHE_MAGIC = 0x5754424f, // "OBTW"
    // Raise when the encoders or their settings change, to make every file again.
    CACHE_VERSION = 1,
    CACHE_MAX_BYTES = 0x7fffffff,
    BLOCK_BYTES = 16,
    // Blocks a thread takes at a time: about a millisecond's work.
    UNIT_BLOCKS = 1024,
    // Beyond this, images the GPU cannot read compressed are drawn at half size.
    PLAIN_MAX_BYTES = 512 << 20,
    MAX_THREADS = 64
};

struct SFileHeader {
    uint32 magic, version;
    uint64 key[2];
    uint32 codec, width, height, levels;
    uint64 bytes;
    uint64 sum[2];
};
typedef char check_file_header_size[sizeof(SFileHeader) == 64 ? 1 : -1];

enum EStage {
    STAGE_NEW,
    // Not in the cache.
    STAGE_MISSING,
    // One thread is reading or decoding it.
    STAGE_BUSY,
    // Decoded. Any thread may take its next rows of blocks.
    STAGE_BLOCKS,
    STAGE_DONE
};

struct SItem {
    EStage stage;
    uint32 codec, skip;
    uint64 key[2];
    // The decoded levels while they are compressed, and the finished ones.
    uint8 *rgba, *out;
    STextureImageSDL source, target;
    // The next rows of blocks to take, and how many are not finished.
    uint32 level, row, left;
};

struct SPool {
    SDL_Mutex *mutex;
    SDL_Condition *changed;
    SWorldImage *images;
    SItem *items;
    uint32 count, next, done, cached, damaged;
    // Texels, counting every level.
    uint64 texels, texelsDone;
    uint64 inFlight, limit;
    bool stop, written;
    char error[256];
};

bool s_bc7, s_bc5;
char s_folder[1024];

uint64 Mix(uint64 v)
{
    v = (v ^ v >> 32) * 0xd6e8feb86659fd93ull;
    v = (v ^ v >> 32) * 0xd6e8feb86659fd93ull;
    return v ^ v >> 32;
}

// 128 bits, several gigabytes a second. It tells files apart and finds damaged
// ones. It is no defence against a file made to deceive it.
void Hash(const uint8 *data, size_t bytes, uint64 seed, uint64 *out)
{
    uint64 lanes[4] = { seed ^ 0x243f6a8885a308d3ull, seed ^ 0x13198a2e03707344ull, seed ^ 0xa4093822299f31d0ull,
        seed ^ 0x082efa98ec4e6c89ull };
    for (size_t i = 0; i < bytes; i += 32) {
        uint64 words[4] = {};
        if (bytes - i >= sizeof(words))
            SDL_memcpy(words, data + i, sizeof(words));
        else
            SDL_memcpy(words, data + i, bytes - i);
        for (int k = 0; k < 4; ++k) {
            const uint64 v = (lanes[k] ^ words[k]) * 0x9e3779b97f4a7c15ull;
            lanes[k] = v ^ v >> 32;
        }
    }
    uint64 h = bytes;
    for (int k = 0; k < 4; ++k)
        h = Mix(h ^ lanes[k]);
    out[0] = h;
    for (int k = 0; k < 4; ++k)
        h = Mix(h + lanes[3 - k]);
    out[1] = h;
}

uint32 Blocks(uint32 texels)
{
    return (texels + 3) / 4;
}

// Lightmaps stay RGBA8: BC7 flattens the finest steps of a dark gradient into
// squares, and a lightmap is drawn far larger than its texels. Direct3D 12
// needs sides that are multiples of four.
uint32 ImageCodec(const SWorldImage &im)
{
    if ((im.layout.lWidth | im.layout.lHeight) & 3 || im.use == WORLD_IMAGE_LIGHT)
        return TEXTURE_CODEC_RGBA8;
    if (im.use == WORLD_IMAGE_NORMAL && s_bc5)
        return TEXTURE_CODEC_BC5;
    return s_bc7 ? TEXTURE_CODEC_BC7 : TEXTURE_CODEC_RGBA8;
}

STextureImageSDL BlockLayout(const STextureImageSDL &source, uint32 codec)
{
    STextureImageSDL out = source;
    out.lCodec = codec;
    out.lSize = 0;
    for (uint32 i = 0; i < out.lLevels; ++i) {
        out.LevelOffset[i] = out.lSize;
        out.lSize += Blocks(out.LevelWidth[i]) * Blocks(out.LevelHeight[i]) * BLOCK_BYTES;
    }
    return out;
}

// One channel of a block whose texels are four bytes apart, as eight steps
// between two values: its extremes, then twice the best fit for those steps.
uint32 Bc4Steps(const uint8 *texels, int high, int low, uint8 *steps)
{
    int values[8] = { high, low };
    for (int i = 1; i < 7; ++i)
        values[i + 1] = ((7 - i) * high + i * low + 3) / 7;
    uint32 error = 0;
    for (int i = 0; i < 16; ++i) {
        int best = 256 * 256;
        for (int k = 0; k < 8; ++k) {
            const int d = texels[i * 4] - values[k];
            if (d * d < best) {
                best = d * d;
                steps[i] = static_cast<uint8>(k);
            }
        }
        error += best;
    }
    return error;
}

void Bc4Block(const uint8 *texels, uint8 *out)
{
    int high = 0, low = 255;
    for (int i = 0; i < 16; ++i) {
        high = SDL_max(high, texels[i * 4]);
        low = SDL_min(low, texels[i * 4]);
    }
    uint8 steps[16] = {};
    uint32 error = high > low ? Bc4Steps(texels, high, low, steps) : 0;
    for (int pass = 0; pass < 2 && error; ++pass) {
        float a = 0, b = 0, c = 0, x = 0, y = 0;
        for (int i = 0; i < 16; ++i) {
            const float w = steps[i] == 0 ? 1.0f : steps[i] == 1 ? 0.0f
                                                                 : (8 - steps[i]) / 7.0f;
            const float value = texels[i * 4];
            a += w * w;
            b += w * (1 - w);
            c += (1 - w) * (1 - w);
            x += w * value;
            y += (1 - w) * value;
        }
        const float det = a * c - b * b;
        if (det < 1e-4f)
            break;
        const int h = static_cast<int>(SDL_clamp((x * c - y * b) / det, 0.0f, 255.0f) + .5f);
        const int l = static_cast<int>(SDL_clamp((y * a - x * b) / det, 0.0f, 255.0f) + .5f);
        uint8 fitted[16] = {};
        if (h <= l)
            break;
        const uint32 e = Bc4Steps(texels, h, l, fitted);
        if (e >= error)
            break;
        error = e;
        high = h;
        low = l;
        SDL_memcpy(steps, fitted, sizeof(steps));
    }
    out[0] = static_cast<uint8>(high);
    out[1] = static_cast<uint8>(low);
    uint64 bits = 0;
    for (int i = 0; i < 16; ++i)
        bits |= static_cast<uint64>(steps[i]) << 3 * i;
    for (int i = 0; i < 6; ++i)
        out[2 + i] = static_cast<uint8>(bits >> 8 * i);
}

// The shader rebuilds the third axis of a unit vector, so shorten or lengthen
// what is not one: an averaged level's texel, mostly.
void Normalize(uint8 *texel)
{
    const float x = texel[0] / 127.5f - 1, y = texel[1] / 127.5f - 1, z = SDL_max(texel[2] / 127.5f - 1, 0.0f);
    const float length = SDL_sqrtf(x * x + y * y + z * z);
    if (length < .01f || SDL_fabsf(length - 1) < .008f)
        return;
    texel[0] = static_cast<uint8>((x / length + 1) * 127.5f + .5f);
    texel[1] = static_cast<uint8>((y / length + 1) * 127.5f + .5f);
}

void EncodeRows(const SItem &item, uint32 level, uint32 row, uint32 rows)
{
    bc7enc_compress_block_params params;
    bc7enc_compress_block_params_init(&params);
    bc7enc_compress_block_params_init_linear_weights(&params);
    // More partitions cost up to twice the time for .2 dB on real textures.
    params.m_max_partitions_mode = 8;
    const uint32 w = item.source.LevelWidth[level], h = item.source.LevelHeight[level], across = Blocks(w);
    const uint8 *src = item.rgba + item.source.LevelOffset[level];
    uint8 *out = item.out + item.target.LevelOffset[level] + size_t(row) * across * BLOCK_BYTES;
    for (uint32 by = row; by < row + rows; ++by)
        for (uint32 bx = 0; bx < across; ++bx, out += BLOCK_BYTES) {
            uint8 texels[64];
            for (uint32 i = 0; i < 16; ++i) {
                const uint32 x = SDL_min(bx * 4 + i % 4, w - 1), y = SDL_min(by * 4 + i / 4, h - 1);
                SDL_memcpy(texels + i * 4, src + (size_t(y) * w + x) * 4, 4);
            }
            if (item.codec == TEXTURE_CODEC_BC7) {
                bc7enc_compress_block(out, texels, &params);
                continue;
            }
            for (uint32 i = 0; i < 16; ++i)
                Normalize(texels + i * 4);
            Bc4Block(texels, out);
            Bc4Block(texels + 1, out + 8);
        }
}

// The PNG as RGBA8 levels, less the first item.skip.
bool Decode(const SWorldImage &im, SItem &item)
{
    const uint32 w = im.layout.lWidth, h = im.layout.lHeight;
    SDL_Surface *pixels = SDL_LoadPNG_IO(SDL_IOFromConstMem(im.png, im.pngBytes), true);
    if (!pixels)
        return SDL_SetError("could not decode surface PNG");
    if (pixels->format != SDL_PIXELFORMAT_RGBA32) {
        SDL_Surface *src = pixels;
        pixels = SDL_ConvertSurface(src, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(src);
        if (!pixels)
            return SDL_SetError("could not convert surface PNG");
    }
    STextureImageSDL &layout = item.source;
    layout = im.layout;
    item.rgba = static_cast<uint8 *>(SDL_malloc(layout.lSize));
    if (!item.rgba || pixels->w != int(w) || pixels->h != int(h)) {
        SDL_DestroySurface(pixels);
        return SDL_SetError("invalid world texture dimensions or allocation failure");
    }
    for (uint32 y = 0; y < h; ++y)
        SDL_memcpy(item.rgba + size_t(y) * w * 4, static_cast<uint8 *>(pixels->pixels) + size_t(y) * pixels->pitch, w * 4);
    SDL_DestroySurface(pixels);
    TextureBuildMips(item.rgba, &layout, false);
    if (item.skip) {
        const uint32 from = layout.LevelOffset[item.skip];
        layout.lLevels -= item.skip;
        layout.lSize -= from;
        SDL_memmove(item.rgba, item.rgba + from, layout.lSize);
        for (uint32 i = 0; i < layout.lLevels; ++i) {
            layout.LevelWidth[i] = layout.LevelWidth[i + item.skip];
            layout.LevelHeight[i] = layout.LevelHeight[i + item.skip];
            layout.LevelOffset[i] = layout.LevelOffset[i + item.skip] - from;
        }
        layout.lWidth = layout.LevelWidth[0];
        layout.lHeight = layout.LevelHeight[0];
        if (uint8 *shrunk = static_cast<uint8 *>(SDL_realloc(item.rgba, layout.lSize)))
            item.rgba = shrunk;
    }
    return true;
}

void FilePath(const SItem &item, char *path, size_t bytes)
{
    SDL_snprintf(path, bytes, "%s/world_%016" SDL_PRIx64 "%016" SDL_PRIx64 ".obmtex", s_folder, item.key[0], item.key[1]);
}

SFileHeader FileHeader(const SItem &item)
{
    SFileHeader header = { CACHE_MAGIC, CACHE_VERSION, { item.key[0], item.key[1] }, item.codec, item.target.lWidth,
        item.target.lHeight, item.target.lLevels, item.target.lSize, {} };
    Hash(item.out, item.target.lSize, CACHE_VERSION, header.sum);
    return header;
}

// The image's blocks from its file. Anything unexpected in it makes it again.
bool ReadCache(SItem &item, bool *damaged)
{
    char path[sizeof(s_folder) + 64];
    FilePath(item, path, sizeof(path));
    SDL_IOStream *file = SDL_IOFromFile(path, "rb");
    if (!file)
        return false;
    const uint32 bytes = item.target.lSize;
    SFileHeader header;
    bool ok = SDL_GetIOSize(file) == Sint64(sizeof(header) + bytes) &&
        SDL_ReadIO(file, &header, sizeof(header)) == sizeof(header);
    item.out = ok ? static_cast<uint8 *>(SDL_malloc(bytes)) : nullptr;
    ok = item.out && SDL_ReadIO(file, item.out, bytes) == bytes;
    SDL_CloseIO(file);
    if (ok) {
        const SFileHeader expected = FileHeader(item);
        ok = !SDL_memcmp(&header, &expected, sizeof(header));
    }
    if (!ok) {
        *damaged = true;
        SDL_free(item.out);
        item.out = nullptr;
    }
    return ok;
}

bool WriteCache(const SItem &item)
{
    char path[sizeof(s_folder) + 64], part[sizeof(path) + 8];
    FilePath(item, path, sizeof(path));
    SDL_snprintf(part, sizeof(part), "%s.part", path);
    SDL_IOStream *file = SDL_IOFromFile(part, "wb");
    if (!file)
        return false;
    const SFileHeader header = FileHeader(item);
    bool ok = SDL_WriteIO(file, &header, sizeof(header)) == sizeof(header) &&
        SDL_WriteIO(file, item.out, item.target.lSize) == item.target.lSize;
    ok = SDL_CloseIO(file) && ok && SDL_RenamePath(part, path);
    if (!ok)
        SDL_RemovePath(part);
    return ok;
}

// Drops the oldest files of other levels once there is more than CACHE_MAX_BYTES.
void TrimCache(const SPool &pool)
{
    struct SFile {
        SDL_Time time;
        uint64 bytes;
    };
    int count = 0;
    char **names = SDL_GlobDirectory(s_folder, "world_*.obmtex", 0, &count);
    SFile *files = names && count ? static_cast<SFile *>(SDL_calloc(count, sizeof(SFile))) : nullptr;
    uint64 total = 0;
    char path[sizeof(s_folder) + 64], used[sizeof(path)];
    for (int i = 0; files && i < count; ++i) {
        SDL_PathInfo info;
        SDL_snprintf(path, sizeof(path), "%s/%s", s_folder, names[i]);
        if (!SDL_GetPathInfo(path, &info))
            continue;
        total += info.size;
        files[i] = { info.modify_time, info.size };
        for (uint32 k = 0; k < pool.count && files[i].bytes; ++k) {
            FilePath(pool.items[k], used, sizeof(used));
            if (pool.items[k].codec != TEXTURE_CODEC_RGBA8 && !SDL_strcmp(path, used))
                files[i].bytes = 0;
        }
    }
    while (files && total > CACHE_MAX_BYTES) {
        int oldest = -1;
        for (int i = 0; i < count; ++i)
            if (files[i].bytes && (oldest < 0 || files[i].time < files[oldest].time))
                oldest = i;
        if (oldest < 0)
            break;
        SDL_snprintf(path, sizeof(path), "%s/%s", s_folder, names[oldest]);
        SDL_RemovePath(path);
        total -= files[oldest].bytes;
        files[oldest].bytes = 0;
    }
    SDL_free(files);
    SDL_free(names);
}

// What decoding an image takes at most: the PNG's texels before and after
// their conversion, or its levels and the blocks made from them.
uint64 Cost(const SItem &item)
{
    return uint64(item.source.lWidth) * item.source.lHeight * 8;
}

// The functions below run with the pool locked, and unlock it while they work.
void Fail(SPool &pool, const char *error)
{
    if (!pool.stop)
        SDL_strlcpy(pool.error, error, sizeof(pool.error));
    pool.stop = true;
}

void Finish(SPool &pool, uint32 i)
{
    SItem &item = pool.items[i];
    SWorldImage &im = pool.images[i];
    im.layout = item.target;
    im.pixels = item.out;
    item.out = nullptr;
    item.stage = STAGE_DONE;
    ++pool.done;
}

void Look(SPool &pool, uint32 i)
{
    SItem &item = pool.items[i];
    if (item.stage == STAGE_DONE)
        return;
    bool hit = false, damaged = false;
    item.stage = STAGE_BUSY;
    if (item.codec != TEXTURE_CODEC_RGBA8 && s_folder[0]) {
        SDL_UnlockMutex(pool.mutex);
        const SWorldImage &im = pool.images[i];
        Hash(im.png, im.pngBytes, uint64(item.codec) << 32 | CACHE_VERSION, item.key);
        hit = ReadCache(item, &damaged);
        SDL_LockMutex(pool.mutex);
        pool.damaged += damaged;
    }
    item.stage = STAGE_MISSING;
    if (hit) {
        pool.texelsDone += item.source.lSize / 4;
        ++pool.cached;
        Finish(pool, i);
    }
}

void DecodeImage(SPool &pool, uint32 i)
{
    SItem &item = pool.items[i];
    const uint64 cost = Cost(item), texels = item.source.lSize / 4;
    item.stage = STAGE_BUSY;
    pool.inFlight += cost;
    SDL_UnlockMutex(pool.mutex);
    bool ok = Decode(pool.images[i], item);
    if (ok && item.codec != TEXTURE_CODEC_RGBA8) {
        item.out = static_cast<uint8 *>(SDL_malloc(item.target.lSize));
        ok = item.out || SDL_OutOfMemory();
    }
    SDL_LockMutex(pool.mutex);
    if (!ok) {
        Fail(pool, SDL_GetError());
    } else if (item.codec == TEXTURE_CODEC_RGBA8) {
        item.target = item.source;
        item.out = item.rgba;
        item.rgba = nullptr;
        pool.inFlight -= cost;
        pool.texelsDone += texels;
        Finish(pool, i);
    } else {
        item.stage = STAGE_BLOCKS;
    }
}

void EncodeImage(SPool &pool, uint32 i)
{
    SItem &item = pool.items[i];
    const uint32 level = item.level, row = item.row, across = Blocks(item.source.LevelWidth[level]),
                 down = Blocks(item.source.LevelHeight[level]), rows = SDL_min(SDL_max(UNIT_BLOCKS / across, 1u), down - row);
    item.row += rows;
    if (item.row == down) {
        item.row = 0;
        ++item.level;
    }
    SDL_UnlockMutex(pool.mutex);
    EncodeRows(item, level, row, rows);
    SDL_LockMutex(pool.mutex);
    pool.texelsDone += uint64(item.source.LevelWidth[level]) * SDL_min(rows * 4, item.source.LevelHeight[level] - row * 4);
    item.left -= rows;
    if (item.left)
        return;
    SDL_UnlockMutex(pool.mutex);
    SDL_free(item.rgba);
    item.rgba = nullptr;
    const bool written = s_folder[0] && WriteCache(item);
    SDL_LockMutex(pool.mutex);
    pool.written = pool.written || written;
    pool.inFlight -= Cost(item);
    Finish(pool, i);
}

// Finish what is in memory before decoding another image, the largest first:
// the last ones to be decoded each have one thread to themselves.
bool Step(SPool &pool)
{
    uint32 largest = pool.count;
    for (uint32 i = 0; i < pool.next; ++i) {
        const SItem &item = pool.items[i];
        if (item.stage == STAGE_BLOCKS && item.level < item.target.lLevels) {
            EncodeImage(pool, i);
            return true;
        }
        if (item.stage == STAGE_MISSING && (!pool.inFlight || pool.inFlight + Cost(item) <= pool.limit) &&
            (largest == pool.count || Cost(item) > Cost(pool.items[largest])))
            largest = i;
    }
    if (pool.next < pool.count)
        Look(pool, pool.next++);
    else if (largest < pool.count)
        DecodeImage(pool, largest);
    else
        return false;
    return true;
}

int SDLCALL PoolThread(void *data)
{
    SPool &pool = *static_cast<SPool *>(data);
    SDL_LockMutex(pool.mutex);
    while (!pool.stop && pool.done < pool.count) {
        if (Step(pool))
            SDL_BroadcastCondition(pool.changed);
        else
            SDL_WaitCondition(pool.changed, pool.mutex);
    }
    SDL_UnlockMutex(pool.mutex);
    return 0;
}

// Phones share what they have with the rest of the system.
void HalvePlainImages(SPool &pool)
{
    uint64 total = 0;
    uint32 halved = 0;
    for (uint32 i = 0; i < pool.count; ++i)
        if (pool.items[i].codec == TEXTURE_CODEC_RGBA8 && pool.images[i].png)
            total += uint64(pool.items[i].source.lWidth) * pool.items[i].source.lHeight * 4;
    while (total > PLAIN_MAX_BYTES) {
        SItem *largest = nullptr;
        for (uint32 i = 0; i < pool.count; ++i) {
            SItem &item = pool.items[i];
            const STextureImageSDL &l = item.source;
            if (item.codec == TEXTURE_CODEC_RGBA8 && pool.images[i].png && pool.images[i].use != WORLD_IMAGE_LIGHT && item.skip + 1 < l.lLevels &&
                (!largest || l.LevelWidth[item.skip] * l.LevelHeight[item.skip] > largest->source.LevelWidth[largest->skip] * largest->source.LevelHeight[largest->skip]))
                largest = &item;
        }
        if (!largest)
            break;
        const STextureImageSDL &l = largest->source;
        const uint32 skip = largest->skip++;
        total -= (uint64(l.LevelWidth[skip]) * l.LevelHeight[skip] - uint64(l.LevelWidth[skip + 1]) * l.LevelHeight[skip + 1]) * 4;
        ++halved;
    }
    if (halved)
        SDL_Log("world: loaded surface images at half size %u times to fit %u MiB uncompressed", halved, static_cast<uint32>(PLAIN_MAX_BYTES >> 20));
}
} // namespace

void WorldTexturesSetup(bool bc7, bool bc5, const char *cacheFolder)
{
    s_bc7 = bc7;
    s_bc5 = bc5;
    SDL_strlcpy(s_folder, cacheFolder, sizeof(s_folder));
}

bool WorldTexturesPrepare(SWorldImage *images, uint32 count, bool (*progress)(int), int from, int to)
{
    if (!count)
        return true;
    const uint64 start = SDL_GetTicks();
    SPool pool = {};
    pool.images = images;
    pool.count = count;
    // Room for three of the largest images on a PC with 16 GB of memory.
    pool.limit = SDL_clamp(uint64(SDL_GetSystemRAM()) << 15, uint64(64) << 20, uint64(512) << 20);
    pool.items = static_cast<SItem *>(SDL_calloc(count, sizeof(SItem)));
    pool.mutex = SDL_CreateMutex();
    pool.changed = SDL_CreateCondition();
    uint64 decoded = 0;
    for (uint32 i = 0; pool.items && i < count; ++i) {
        SItem &item = pool.items[i];
        if (!images[i].png) {
            // Its levels are ready.
            item.stage = STAGE_DONE;
            ++pool.done;
            continue;
        }
        item.codec = ImageCodec(images[i]);
        item.source = images[i].layout;
        item.target = BlockLayout(item.source, item.codec);
        for (uint32 level = 0; level < item.source.lLevels; ++level)
            item.left += Blocks(item.source.LevelHeight[level]);
        pool.texels += item.source.lSize / 4;
        decoded += uint64(item.source.lWidth) * item.source.lHeight * 4;
    }
    SDL_Thread *threads[MAX_THREADS];
    int running = 0;
    if (!pool.items || !pool.mutex || !pool.changed) {
        Fail(pool, "could not allocate world textures");
    } else {
        HalvePlainImages(pool);
        bc7enc_compress_block_init();
        if (s_folder[0])
            SDL_CreateDirectory(s_folder);
        // One core stays free to draw the progress bar.
        const int wanted = SDL_clamp(SDL_GetNumLogicalCPUCores() - 1, 1, int(MAX_THREADS));
        while (running < wanted && (threads[running] = SDL_CreateThread(PoolThread, "obm-worldtex", &pool)))
            ++running;
    }
    SDL_LockMutex(pool.mutex);
    while (!pool.stop && pool.done < count) {
        // Without threads, do the work here.
        if (running)
            SDL_WaitConditionTimeout(pool.changed, pool.mutex, 50);
        else if (!Step(pool))
            Fail(pool, "world textures stalled");
        const int percent = from + static_cast<int>((to - from) * pool.texelsDone / SDL_max(pool.texels, uint64(1)));
        SDL_UnlockMutex(pool.mutex);
        const bool go = progress(percent);
        SDL_LockMutex(pool.mutex);
        if (!go)
            Fail(pool, "world preparation cancelled");
    }
    SDL_BroadcastCondition(pool.changed);
    SDL_UnlockMutex(pool.mutex);
    while (running)
        SDL_WaitThread(threads[--running], nullptr);
    uint64 bytes = 0;
    for (uint32 i = 0; i < count; ++i) {
        images[i].png = nullptr;
        bytes += images[i].layout.lSize;
        if (pool.items) {
            SDL_free(pool.items[i].rgba);
            SDL_free(pool.items[i].out);
        }
    }
    if (pool.written && !pool.stop)
        TrimCache(pool);
    SDL_free(pool.items);
    SDL_DestroyCondition(pool.changed);
    SDL_DestroyMutex(pool.mutex);
    if (pool.stop)
        return SDL_SetError("%s", pool.error);
    if (pool.damaged)
        SDL_Log("world: made %u damaged files in the texture cache again", pool.damaged);
    SDL_Log("world: loaded %u surface images in %.2f s, %u of them from the texture cache: %.0f MiB with mipmaps, from %.0f MiB decoded",
        count, (SDL_GetTicks() - start) / 1000.0, pool.cached, bytes / 1048576.0, decoded / 1048576.0);
    return true;
}
