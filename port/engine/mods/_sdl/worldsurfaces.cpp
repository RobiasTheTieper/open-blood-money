#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/mods/_sdl/modglbparse.h"
#include "engine/drawing/old/_sdl/drawlistsdl.h"
#include "engine/drawing/old/_sdl/texturemipsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

namespace {
struct Image {
    STextureImageSDL layout;
    uint8 *pixels;
    SDL_GPUTexture *texture;
};

struct Batch {
    SDrawWorldVertexSDL *vertices;
    uint32 *indices;
    uint32 vertexCapacity, indexCapacity, vertexCount, indexCount;
    SDL_GPUBuffer *vb, *ib;
    uint32 maps[4];
    float properties[4][4];
    float bounds[6];
};

// The original primitive still owns the transform, visibility, door
// controller and bounds. Its temporary header handle identifies the draw.
struct Scene {
    Image images[1025];
    Batch batches[1025];
    uint16 handles[0x9000];
    uint32 imageCount, batchCount, vertexCount, indexCount;
    size_t textureBytes;
    SDL_GPUDevice *device;
};
Scene scene;

int ReadImage(lua_State *L)
{
    size_t bytes;
    const char *data = luaL_checklstring(L, 1, &bytes);
    uint32 w, h;
    if (scene.imageCount >= SDL_arraysize(scene.images) - 1 ||
        !ModGlbPngSizeAllowed(reinterpret_cast<const uint8 *>(data), bytes, &w, &h) ||
        (scene.textureBytes += size_t(w) * h * 4) > 512u * 1024 * 1024)
        return luaL_error(L, "invalid or oversized world surface image");
    SDL_Surface *src = SDL_LoadPNG_IO(SDL_IOFromConstMem(data, bytes), true);
    if (!src)
        return luaL_error(L, "could not decode surface PNG");
    SDL_Surface *pixels = SDL_ConvertSurface(src, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(src);
    if (!pixels)
        return luaL_error(L, "could not convert surface PNG");
    Image &im = scene.images[++scene.imageCount];
    const uint32 size = TextureMipLayout(w, h, &im.layout);
    im.pixels = static_cast<uint8 *>(SDL_malloc(size));
    if (!im.pixels || pixels->w != int(w) || pixels->h != int(h)) {
        SDL_DestroySurface(pixels);
        return luaL_error(L, "invalid world texture dimensions or allocation failure");
    }
    for (uint32 y = 0; y < h; ++y)
        SDL_memcpy(im.pixels + y * w * 4, static_cast<uint8 *>(pixels->pixels) + y * pixels->pitch, w * 4);
    SDL_DestroySurface(pixels);
    TextureBuildMips(im.pixels, &im.layout, false);
    lua_pushinteger(L, scene.imageCount);
    return 1;
}

static float Number(lua_State *L, int table, int index)
{
    lua_rawgeti(L, table, index);
    const float f = static_cast<float>(luaL_checknumber(L, -1));
    lua_pop(L, 1);
    if (!(SDL_fabsf(f) < 1e9f))
        luaL_error(L, "invalid surface parameter");
    return f;
}

int Begin(lua_State *L)
{
    uint32 nv = static_cast<uint32>(luaL_checkinteger(L, 1));
    uint32 ni = static_cast<uint32>(luaL_checkinteger(L, 2));
    if (scene.batchCount >= SDL_arraysize(scene.batches) - 1 || !nv || !ni ||
        nv > 12000000 - scene.vertexCount || ni > 12000000 - scene.indexCount)
        return luaL_error(L, "world surface geometry budget exceeded");
    Batch &b = scene.batches[++scene.batchCount];
    for (int i = 0; i < 4; ++i) {
        b.maps[i] = static_cast<uint32>(luaL_checkinteger(L, 3 + i));
        if (b.maps[i] > scene.imageCount)
            return luaL_error(L, "unknown world texture");
    }
    for (int i = 0; i < 3; ++i) {
        b.bounds[i] = 1e6f;
        b.bounds[i + 3] = -1e6f;
    }
    for (int i = 0; i < 16; ++i)
        b.properties[i / 4][i % 4] = Number(L, 7, i + 1);
    b.properties[1][3] = static_cast<float>(scene.images[b.maps[3]].layout.lWidth);
    b.vertexCapacity = nv;
    b.indexCapacity = ni;
    scene.vertexCount += nv;
    scene.indexCount += ni;
    b.vertices = static_cast<SDrawWorldVertexSDL *>(SDL_malloc(sizeof(*b.vertices) * nv));
    b.indices = static_cast<uint32 *>(SDL_malloc(sizeof(*b.indices) * ni));
    if (!b.vertices || !b.indices)
        return luaL_error(L, "could not allocate surface buffers");
    lua_pushinteger(L, scene.batchCount);
    return 1;
}

struct Stream {
    const uint8 *data;
    uint32 stride, component;

    float get(uint32 i, uint32 k) const
    {
        float v;
        SDL_memcpy(&v, data + size_t(i) * stride + 4 * k, 4);
        return v;
    }

    uint32 index(uint32 i) const
    {
        if (!data)
            return i;
        uint32 v = 0;
        SDL_memcpy(&v, data + size_t(i) * stride, component);
        return v;
    }
};

static uint32 Integer(lua_State *L, int table, int item)
{
    lua_rawgeti(L, table, item);
    lua_Integer value = luaL_checkinteger(L, -1);
    lua_pop(L, 1);
    if (value < 0 || value > 0x7fffffff)
        luaL_error(L, "invalid surface offset");
    return static_cast<uint32>(value);
}

// The trusted Lua reader has already checked accessor type, normalization,
// arity, stride and view range. Check spans again at the native boundary.
Stream Access(lua_State *L, int arg, const uint8 *data, size_t size, uint32 count, int width, bool variable)
{
    if (lua_isnil(L, arg))
        return {};
    uint32 start = Integer(L, arg, 1);
    uint32 stride = Integer(L, arg, 2);
    uint32 component = Integer(L, arg, 3);
    if ((component != 4 && (!variable || (component != 1 && component != 2))) ||
        stride < component * width || stride > 252 || uint64(start) + uint64(stride) * (count - 1) + component * width > size)
        luaL_error(L, "invalid surface stream");
    return { data + start, stride, component };
}

static uint8 Byte(float f)
{
    return static_cast<uint8>(SDL_clamp(f, 0.0f, 1.0f) * 255.f + .5f);
}

int Append(lua_State *L)
{
    Batch &b = scene.batches[scene.batchCount];
    size_t size;
    const uint8 *data = reinterpret_cast<const uint8 *>(luaL_checklstring(L, 1, &size));
    uint32 nv = static_cast<uint32>(luaL_checkinteger(L, 2));
    uint32 ni = static_cast<uint32>(luaL_checkinteger(L, 3));
    if (!nv || !ni || ni % 3 || nv > b.vertexCapacity - b.vertexCount || ni > b.indexCapacity - b.indexCount)
        return luaL_error(L, "invalid surface dimensions");
    Stream pos = Access(L, 4, data, size, nv, 3, false), normal = Access(L, 5, data, size, nv, 3, false);
    Stream uv = Access(L, 6, data, size, nv, 2, false), color = Access(L, 7, data, size, nv, 3, true);
    Stream index = Access(L, 8, data, size, ni, 1, true);
    Stream lightUV = Access(L, 11, data, size, nv, 2, false);
    if (b.maps[3] && !lightUV.data)
        return luaL_error(L, "missing lightmap coordinates");
    if (!pos.data || !normal.data)
        return luaL_error(L, "surface needs positions and normals");
    // Three columns and a translation in game centimetres. The inverse
    // transpose preserves authored normals under non-uniform node scales.
    float m[4][3], n[3][3];
    for (int i = 0; i < 12; ++i)
        m[i / 3][i % 3] = Number(L, 9, i + 1);
    for (int j = 0; j < 3; ++j) {
        const float *a = m[(j + 1) % 3], *d = m[(j + 2) % 3];
        for (int i = 0; i < 3; ++i)
            n[j][i] = a[(i + 1) % 3] * d[(i + 2) % 3] - a[(i + 2) % 3] * d[(i + 1) % 3];
    }
    float det = 0;
    for (int i = 0; i < 3; ++i)
        det += n[0][i] * m[0][i];
    if (!(SDL_fabsf(det) > 1e-12f))
        return luaL_error(L, "singular world surface transform");
    for (uint32 i = 0; i < nv; ++i) {
        SDrawWorldVertexSDL &out = b.vertices[b.vertexCount + i];
        float norm[3] = {}, length = 0;
        for (int k = 0; k < 3; ++k) {
            float p = m[3][k];
            for (int j = 0; j < 3; ++j) {
                p += m[j][k] * pos.get(i, j);
                norm[k] += n[j][k] * normal.get(i, j);
            }
            if (!(SDL_fabsf(p) < 1e6f && SDL_fabsf(norm[k]) < 1e18f))
                return luaL_error(L, "invalid world surface vertex");
            out.base.Position[k] = p;
            length += norm[k] * norm[k];
            float value = 1;
            if (color.data) {
                if (color.component == 4)
                    value = color.get(i, k);
                else {
                    uint16 v = 0;
                    SDL_memcpy(&v, color.data + size_t(i) * color.stride + k * color.component, color.component);
                    value = v / (color.component == 2 ? 65535.f : 255.f);
                }
            }
            if (!(value >= 0 && value <= 1))
                return luaL_error(L, "invalid surface light");
            out.base.Color[k] = Byte(SDL_sqrtf(value));
        }
        out.base.Position[3] = 1;
        out.base.Color[3] = 255;
        const float scale = (det < 0 ? -.5f : .5f) / SDL_sqrtf(SDL_max(1e-30f, length));
        for (int k = 0; k < 3; ++k)
            out.normal[k] = Byte(.5f + norm[k] * scale);
        out.normal[3] = 255;
        for (int k = 0; k < 2; ++k) {
            float coord = uv.data ? uv.get(i, k) : 0;
            if (!(SDL_fabsf(coord) < 1e6f))
                return luaL_error(L, "invalid surface UV");
            out.base.UV[k] = coord;
            const float light = lightUV.data ? lightUV.get(i, k) : 0;
            if (!(light >= -.001f && light <= 1.001f))
                return luaL_error(L, "invalid lightmap UV");
            out.lightUV[k] = light;
        }
    }
    // A double door may be one glTF primitive. Classify each triangle by
    // centroid against the same plane used for its collision controller.
    float plane[4] = {};
    if (!lua_isnil(L, 10))
        for (int k = 0; k < 4; ++k)
            plane[k] = Number(L, 10, k + 1);
    for (uint32 i = 0; i < ni; i += 3) {
        uint32 ids[3];
        float side = 0;
        for (int j = 0; j < 3; ++j) {
            uint32 id = index.index(i + j);
            if (id >= nv)
                return luaL_error(L, "invalid surface index");
            ids[j] = b.vertexCount + id;
            for (int k = 0; k < 3; ++k)
                side += b.vertices[ids[j]].base.Position[k] * plane[k];
        }
        if (plane[3] != 0 && ((side > plane[3] * 3) != (plane[3] < 0)))
            continue;
        for (int j = 0; j < 3; ++j) {
            uint32 id = ids[det < 0 && j ? 3 - j : j];
            b.indices[b.indexCount++] = id;
            for (int k = 0; k < 3; ++k) {
                float p = b.vertices[id].base.Position[k];
                b.bounds[k] = SDL_min(b.bounds[k], p);
                b.bounds[k + 3] = SDL_max(b.bounds[k + 3], p);
            }
        }
    }
    b.vertexCount += nv;
    return 0;
}

int Finish(lua_State *L)
{
    Batch &b = scene.batches[scene.batchCount];
    if (!b.indexCount) {
        SDL_free(b.vertices);
        SDL_free(b.indices);
        b = {};
        --scene.batchCount;
        return 0;
    }
    for (float v : b.bounds)
        lua_pushnumber(L, v);
    return 6;
}

int Bind(lua_State *L)
{
    const uint32 handle = static_cast<uint32>(luaL_checkinteger(L, 1));
    const uint32 id = static_cast<uint32>(luaL_checkinteger(L, 2));
    if (handle >= SDL_arraysize(scene.handles) || !id || id > scene.batchCount)
        return luaL_error(L, "invalid surface binding");
    scene.handles[handle] = static_cast<uint16>(id);
    return 0;
}

// The normal frame upload arena grows to its high-water mark. Use temporary
// transfers for the level so it doesn't retain hundreds of MB every frame.
static bool Upload(const void *src, uint32 bytes, SDL_GPUBuffer *buffer, const Image *image)
{
    SDL_GPUTransferBuffer *transfer = GpuCreateUploadBuffer(scene.device, src, bytes);
    if (!transfer)
        return false;
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(scene.device);
    SDL_GPUCopyPass *pass = cmd ? SDL_BeginGPUCopyPass(cmd) : nullptr;
    if (!pass) {
        if (cmd)
            SDL_CancelGPUCommandBuffer(cmd);
        SDL_ReleaseGPUTransferBuffer(scene.device, transfer);
        return false;
    }
    if (image) {
        const STextureImageSDL &m = image->layout;
        for (uint32 i = 0; i < m.lLevels; ++i)
            GpuUploadTextureLevel(pass, transfer, m.LevelOffset[i], image->texture, i, 0, m.LevelWidth[i], m.LevelHeight[i]);
    } else {
        SDL_GPUTransferBufferLocation start = { transfer, 0 };
        SDL_GPUBufferRegion dest = { buffer, 0, bytes };
        SDL_UploadToGPUBuffer(pass, &start, &dest, false);
    }
    SDL_EndGPUCopyPass(pass);
    bool ok = SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(scene.device, transfer);
    return ok;
}

static bool Buffer(SDL_GPUBuffer **out, SDL_GPUBufferUsageFlags usage, const void *src, uint32 bytes)
{
    SDL_GPUBufferCreateInfo info = {};
    info.size = bytes;
    info.usage = usage;
    *out = SDL_CreateGPUBuffer(scene.device, &info);
    return *out && Upload(src, bytes, *out, nullptr);
}

static bool UploadScene()
{
    for (uint32 i = 1; i <= scene.imageCount; ++i) {
        Image &im = scene.images[i];
        im.texture = GpuCreateTexture2D(scene.device, im.layout.lWidth, im.layout.lHeight, im.layout.lLevels);
        if (!im.texture || !Upload(im.pixels, im.layout.lSize, nullptr, &im))
            return false;
        SDL_free(im.pixels);
        im.pixels = nullptr;
    }
    uint32 triangles = 0;
    for (uint32 i = 1; i <= scene.batchCount; ++i) {
        Batch &b = scene.batches[i];
        if (!Buffer(&b.vb, SDL_GPU_BUFFERUSAGE_VERTEX, b.vertices, b.vertexCount * sizeof(*b.vertices)) ||
            !Buffer(&b.ib, SDL_GPU_BUFFERUSAGE_INDEX, b.indices, b.indexCount * sizeof(*b.indices)))
            return false;
        SDL_free(b.vertices);
        SDL_free(b.indices);
        b.vertices = nullptr;
        b.indices = nullptr;
        triangles += b.indexCount / 3;
    }
    SDL_Log("world: uploaded %u triangles in %u surface batches with %u images", triangles, scene.batchCount, scene.imageCount);
    return true;
}
} // namespace

void WorldSurfacesRegister(lua_State *L)
{
    lua_register(L, "surface_image", ReadImage);
    lua_register(L, "surface_begin", Begin);
    lua_register(L, "surface_append", Append);
    lua_register(L, "surface_finish", Finish);
    lua_register(L, "surface_bind", Bind);
}

void WorldSurfacesClear()
{
    for (uint32 i = 1; i <= scene.imageCount; ++i) {
        const Image &im = scene.images[i];
        SDL_free(im.pixels);
        if (im.texture)
            SDL_ReleaseGPUTexture(scene.device, im.texture);
    }
    for (uint32 i = 1; i <= scene.batchCount; ++i) {
        const Batch &b = scene.batches[i];
        SDL_free(b.vertices);
        SDL_free(b.indices);
        if (b.vb)
            SDL_ReleaseGPUBuffer(scene.device, b.vb);
        if (b.ib)
            SDL_ReleaseGPUBuffer(scene.device, b.ib);
    }
    SDL_zero(scene);
}

bool WorldSurfacesUpload(SDL_GPUDevice *device)
{
    if (!scene.batchCount || scene.device)
        return true;
    scene.device = device;
    if (UploadScene())
        return true;
    SDL_Log("world: surface upload failed: %s", SDL_GetError());
    WorldSurfacesClear();
    return false;
}

bool WorldSurfaceBound(uint32 tempHeader)
{
    return tempHeader < SDL_arraysize(scene.handles) && scene.handles[tempHeader] != 0;
}

void DrawWorldSurface(SDrawListSDL *list, uint32 tempHeader, SDrawStateSDL &state,
    SDrawUniformsSDL &vertex, SFragmentUniformsSDL &fragment, const float *eye, uint32 fixAlpha)
{
    Batch &b = scene.batches[scene.handles[tempHeader]];
    if (!b.vb || !b.ib)
        return;
    static const uint8 shader = ShaderIndexSDL("worldsurface");
    state.lShader = shader;
    state.lVertexFormat = DRAW_VERTEX_WORLD;
    SDL_memcpy(fragment.BoneDirection[0], eye, 3 * sizeof(float));
    SDL_memcpy(fragment.BoneDirection[1], b.properties[0], 4 * sizeof(float));
    SDL_memcpy(fragment.BoneDirection[2], b.properties[1], 4 * sizeof(float));
    SDL_memcpy(fragment.BoneColor[0], b.properties[2], 4 * sizeof(float));
    SDL_memcpy(fragment.BoneColor[1], b.properties[3], 4 * sizeof(float));
    for (int i = 0; i < 3; i++)
        fragment.BoneColor[2][i] = vertex.ColorScale[i];
    uint32 u = DrawListAddUniforms(list, &vertex, &fragment);
    const uint32 sampler = DRAW_SAMPLER_LINEAR_REPEAT;
    if (DrawListAddMesh(list, &state, scene.images[b.maps[0]].texture, sampler, u, fixAlpha, b.vb, b.ib, false, 0, b.indexCount, 0)) {
        SDL_GPUTexture *maps[] = { scene.images[b.maps[1]].texture, scene.images[b.maps[2]].texture,
                                  scene.images[b.maps[3]].texture };
        uint32 samplers[] = { sampler, sampler, DRAW_SAMPLER_LINEAR_CLAMP };
        DrawListSetExtraTextures(list, 3, maps, samplers);
    }
}
