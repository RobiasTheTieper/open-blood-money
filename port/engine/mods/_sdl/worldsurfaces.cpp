#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/mods/_sdl/worldtextures.h"
#include "engine/mods/_sdl/modglbparse.h"
#include "engine/drawing/old/_sdl/drawlistsdl.h"
#include "engine/drawing/old/_sdl/texturemipsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"

namespace {
typedef SWorldImage Image;

struct Batch {
    SDrawWorldVertexSDL *vertices;
    uint32 *indices;
    uint32 vertexCapacity, indexCapacity, vertexCount, indexCount;
    SDL_GPUBuffer *vb, *ib;
    uint32 maps[4], probe;
    float properties[4][4];
    float bounds[6];
};

struct Probe {
    uint32 image;
    float uniforms[3][4];
};

// The original primitive still owns the transform, visibility, door
// controller and bounds. Its temporary header handle identifies the draw.
struct Scene {
    Image images[1025];
    Batch batches[8193];
    Probe probes[513];
    uint16 handles[0x3f000];
    uint32 imageCount, batchCount, probeCount, vertexCount, indexCount;
    size_t textureBytes;
    SDL_GPUDevice *device;
};
Scene scene;

// A PNG as RGBA, counted towards the texture budget.
SDL_Surface *Decode(const uint8 *data, size_t bytes, uint32 *w, uint32 *h)
{
    if (scene.imageCount >= SDL_arraysize(scene.images) - 1 || !ModGlbPngSizeAllowed(data, bytes, w, h) ||
        (scene.textureBytes += size_t(*w) * *h * 4) > 1024u * 1024 * 1024) {
        SDL_SetError("invalid or oversized world surface image");
        return nullptr;
    }
    SDL_Surface *src = SDL_LoadPNG_IO(SDL_IOFromConstMem(data, bytes), true);
    if (!src) {
        SDL_SetError("could not decode surface PNG");
        return nullptr;
    }
    SDL_Surface *pixels = SDL_ConvertSurface(src, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(src);
    if (!pixels)
        SDL_SetError("could not convert surface PNG");
    return pixels;
}

} // namespace

uint32 WorldSurfaceImage(const uint8 *data, size_t bytes, uint32 use)
{
    uint32 w, h;
    if (scene.imageCount >= SDL_arraysize(scene.images) - 1 ||
        !ModGlbPngSizeAllowed(reinterpret_cast<const uint8 *>(data), bytes, &w, &h))
        return SDL_SetError("invalid or oversized world surface image");
    // Count decoded sizes, as the exporter does, and a file once however it is used.
    size_t size = size_t(w) * h * 4;
    for (uint32 i = 1; i <= scene.imageCount; ++i)
        if (scene.images[i].png == data)
            size = 0;
    if ((scene.textureBytes += size) > 1024u * 1024 * 1024)
        return SDL_SetError("surface textures take more than 1,024 MiB decoded");
    Image &im = scene.images[++scene.imageCount];
    TextureMipLayout(w, h, &im.layout);
    im.png = data;
    im.pngBytes = bytes;
    im.use = use;
    return scene.imageCount;
}

// The levels come in one picture: the sharpest on the left and the others below
// each other to its right, down to 16 pixels.
uint32 WorldSurfaceProbe(const uint8 *data, size_t bytes, const double *centre, const double *box)
{
    enum { SMALLEST = 16 };
    uint32 w, h;
    if (scene.probeCount >= SDL_arraysize(scene.probes) - 1)
        return SDL_SetError("too many reflection probes");
    SDL_Surface *pixels = Decode(data, bytes, &w, &h);
    if (!pixels)
        return 0;
    if (pixels->w != int(w) || pixels->h != int(h) || h < 4 * SMALLEST || h > 1024 || h & (h - 1) || w != h + h / 2) {
        SDL_DestroySurface(pixels);
        return SDL_SetError("a reflection probe needs 64, 128, 256, 512 or 1024 rows and half as many columns again");
    }
    Image &im = scene.images[++scene.imageCount];
    STextureImageSDL &m = im.layout;
    TextureMipLayout(h, h, &m);
    while (m.LevelWidth[m.lLevels - 1] < SMALLEST)
        m.lSize = m.LevelOffset[--m.lLevels];
    im.pixels = static_cast<uint8 *>(SDL_malloc(m.lSize));
    if (!im.pixels) {
        SDL_DestroySurface(pixels);
        return SDL_SetError("could not allocate a reflection probe");
    }
    for (uint32 i = 0, x = 0, y = 0; i < m.lLevels; ++i) {
        const uint32 n = m.LevelWidth[i];
        for (uint32 row = 0; row < n; ++row)
            SDL_memcpy(im.pixels + m.LevelOffset[i] + row * n * 4,
                static_cast<uint8 *>(pixels->pixels) + (y + row) * pixels->pitch + x * 4, n * 4);
        y += i ? n : 0;
        x = h;
    }
    SDL_DestroySurface(pixels);

    Probe &p = scene.probes[++scene.probeCount];
    p.image = scene.imageCount;
    for (int i = 0; i < 3; ++i) {
        const double lo = box ? box[i] : centre[i], hi = box ? box[i + 3] : centre[i];
        if (!(SDL_fabs(lo) < 1e6 && SDL_fabs(hi) < 1e6 && lo <= centre[i] && centre[i] <= hi))
            return SDL_SetError("the centre of a reflection probe lies outside its room");
        p.uniforms[0][i] = static_cast<float>(lo);
        p.uniforms[1][i] = static_cast<float>(hi);
        p.uniforms[2][i] = static_cast<float>(centre[i]);
    }
    // The mean brightness of the blurriest level, as the shader decodes it.
    const uint8 *texel = im.pixels + m.LevelOffset[m.lLevels - 1];
    float mean = 0;
    for (uint32 i = 0; i < SMALLEST * SMALLEST; ++i, texel += 4) {
        float light = 0;
        for (int k = 0; k < 3; ++k) {
            static const float weights[] = { .2126f, .7152f, .0722f };
            light += weights[k] * texel[k] * texel[k] / (255.f * 255.f);
        }
        mean += light * (64 - 60 * texel[3] / 255.f) / (SMALLEST * SMALLEST);
    }
    p.uniforms[0][3] = 1 / SDL_max(1e-4f, mean);
    p.uniforms[1][3] = box ? 1.f : 0.f;
    p.uniforms[2][3] = static_cast<float>(m.lLevels - 1);
    return scene.probeCount;
}

uint32 WorldSurfaceBegin(uint32 nv, uint32 ni, const uint32 *maps, uint32 probe, const double *properties)
{
    if (scene.batchCount >= SDL_arraysize(scene.batches) - 1 || !nv || !ni ||
        nv > 12000000 - scene.vertexCount || ni > 12000000 - scene.indexCount)
        return SDL_SetError("world surface geometry budget exceeded");
    Batch &b = scene.batches[++scene.batchCount];
    for (int i = 0; i < 4; ++i) {
        b.maps[i] = maps[i];
        if (b.maps[i] > scene.imageCount)
            return SDL_SetError("unknown world texture");
    }
    b.probe = probe;
    if (probe > scene.probeCount)
        return SDL_SetError("unknown reflection probe");
    for (int i = 0; i < 3; ++i) {
        b.bounds[i] = 1e6f;
        b.bounds[i + 3] = -1e6f;
    }
    for (int i = 0; i < 16; ++i) {
        if (!(SDL_fabs(properties[i]) < 1e9))
            return SDL_SetError("invalid surface parameter");
        b.properties[i / 4][i % 4] = static_cast<float>(properties[i]);
    }
    b.properties[1][3] = static_cast<float>(scene.images[b.maps[3]].layout.lWidth);
    b.vertexCapacity = nv;
    b.indexCapacity = ni;
    scene.vertexCount += nv;
    scene.indexCount += ni;
    b.vertices = static_cast<SDrawWorldVertexSDL *>(SDL_malloc(sizeof(*b.vertices) * nv));
    b.indices = static_cast<uint32 *>(SDL_malloc(sizeof(*b.indices) * ni));
    if (!b.vertices || !b.indices)
        return SDL_SetError("could not allocate surface buffers");
    return scene.batchCount;
}

float WorldStream::get(uint32 i, uint32 k) const
{
    float v;
    SDL_memcpy(&v, data + size_t(i) * stride + 4 * k, 4);
    return v;
}

uint32 WorldStream::index(uint32 i) const
{
    if (!data)
        return i;
    uint32 v = 0;
    SDL_memcpy(&v, data + size_t(i) * stride, component);
    return v;
}

static uint8 Byte(float f)
{
    return static_cast<uint8>(SDL_clamp(f, 0.0f, 1.0f) * 255.f + .5f);
}

// Transform a primitive's vertices and add its triangles to a batch.
static bool AppendTriangles(Batch &b, const WorldPrimitive &p, const uint32 *slots, const double *clip)
{
    const WorldStream &pos = p.pos, &normal = p.normal, &uv = p.uv, &color = p.color;
    const WorldStream &index = p.index, &lightUV = p.lightUV;
    const uint32 ni = p.ni;
    // Three columns and a translation in game centimetres. The inverse
    // transpose preserves authored normals under non-uniform node scales.
    float m[4][3], n[3][3];
    for (int i = 0; i < 12; ++i) {
        if (!(SDL_fabs(p.transform[i]) < 1e9))
            return SDL_SetError("invalid world transform");
        m[i / 3][i % 3] = static_cast<float>(p.transform[i]);
    }
    for (int j = 0; j < 3; ++j) {
        const float *a = m[(j + 1) % 3], *d = m[(j + 2) % 3];
        for (int i = 0; i < 3; ++i)
            n[j][i] = a[(i + 1) % 3] * d[(i + 2) % 3] - a[(i + 2) % 3] * d[(i + 1) % 3];
    }
    float det = 0;
    for (int i = 0; i < 3; ++i)
        det += n[0][i] * m[0][i];
    if (!(SDL_fabsf(det) > 1e-12f))
        return SDL_SetError("singular world surface transform");
    for (uint32 i = 0; i < p.nv; ++i) {
        if (slots && !slots[i])
            continue;
        SDrawWorldVertexSDL &out = b.vertices[b.vertexCount + (slots ? slots[i] - 1 : i)];
        float norm[3] = {}, length = 0;
        for (int k = 0; k < 3; ++k) {
            float p = m[3][k];
            for (int j = 0; j < 3; ++j) {
                p += m[j][k] * pos.get(i, j);
                norm[k] += n[j][k] * normal.get(i, j);
            }
            if (!(SDL_fabsf(p) < 1e6f && SDL_fabsf(norm[k]) < 1e18f))
                return SDL_SetError("invalid world surface vertex");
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
                return SDL_SetError("invalid surface light");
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
                return SDL_SetError("invalid surface UV");
            out.base.UV[k] = coord;
            const float light = lightUV.data ? lightUV.get(i, k) : 0;
            if (!(light >= -.001f && light <= 1.001f))
                return SDL_SetError("invalid lightmap UV");
            out.lightUV[k] = light;
        }
    }
    // A double door may be one glTF primitive. Classify each triangle by
    // centroid against the same plane used for its collision controller.
    float plane[4] = {};
    if (clip)
        for (int k = 0; k < 4; ++k)
            plane[k] = static_cast<float>(clip[k]);
    for (uint32 i = 0; i < ni; i += 3) {
        uint32 ids[3];
        float side = 0;
        for (int j = 0; j < 3; ++j) {
            uint32 id = index.index(i + j);
            if (id >= p.nv)
                return SDL_SetError("invalid surface index");
            ids[j] = b.vertexCount + (slots ? slots[id] - 1 : id);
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
    b.vertexCount += p.used ? p.used : p.nv;
    return true;
}

// Streams are validated against the GLB view before the reader queues them.
bool WorldSurfaceAppend(const WorldPrimitive &p, const double *clip)
{
    Batch &b = scene.batches[scene.batchCount];
    const uint32 ni = p.ni, nv = p.used ? p.used : p.nv;
    if (!nv || !ni || ni % 3 || nv > b.vertexCapacity - b.vertexCount || ni > b.indexCapacity - b.indexCount)
        return SDL_SetError("invalid surface dimensions");
    if (b.maps[3] && !p.lightUV.data)
        return SDL_SetError("missing lightmap coordinates");
    if (!p.pos.data || !p.normal.data)
        return SDL_SetError("surface needs positions and normals");
    // Part of a mesh takes only its own vertices along.
    uint32 *slots = nullptr;
    if (p.used) {
        slots = static_cast<uint32 *>(SDL_calloc(p.nv, sizeof(*slots)));
        if (!slots)
            return SDL_SetError("could not allocate surface buffers");
        uint32 count = 0;
        for (uint32 i = 0; i < ni; ++i) {
            const uint32 id = p.index.index(i);
            if (id < p.nv && !slots[id])
                slots[id] = ++count;
        }
        if (count > nv) {
            SDL_free(slots);
            return SDL_SetError("invalid surface index");
        }
    }
    const bool ok = AppendTriangles(b, p, slots, clip);
    SDL_free(slots);
    return ok;
}

bool WorldSurfaceFinish(float *bounds)
{
    Batch &b = scene.batches[scene.batchCount];
    if (!b.indexCount) {
        SDL_free(b.vertices);
        SDL_free(b.indices);
        b = {};
        --scene.batchCount;
        return false;
    }
    SDL_memcpy(bounds, b.bounds, sizeof(b.bounds));
    return true;
}

bool WorldSurfaceBind(uint32 handle, uint32 id)
{
    if (handle >= SDL_arraysize(scene.handles) || !id || id > scene.batchCount)
        return SDL_SetError("invalid surface binding");
    scene.handles[handle] = static_cast<uint16>(id);
    return true;
}

namespace {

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
        TextureUploadLevels(pass, transfer, 0, image->texture, image->layout);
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
        im.texture = TextureCreateForImage(scene.device, im.layout);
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
    SDL_Log("world: limits MiB of surface textures %u of 1024; surface images %u of %u; surface batches %u of %u",
        static_cast<uint32>((scene.textureBytes + (1u << 20) - 1) >> 20), scene.imageCount,
        static_cast<uint32>(SDL_arraysize(scene.images) - 1), scene.batchCount, static_cast<uint32>(SDL_arraysize(scene.batches) - 1));
    SDL_Log("world: uploaded %u triangles in %u surface batches with %u images, %u of them reflections", triangles, scene.batchCount,
        scene.imageCount, scene.probeCount);
    return true;
}
} // namespace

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

bool WorldSurfaceImagesPrepare(bool (*progress)(int), int from, int to)
{
    return WorldTexturesPrepare(scene.images + 1, scene.imageCount, progress, from, to);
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
    const Probe &probe = scene.probes[b.probe];
    SDL_memcpy(fragment.Material, probe.uniforms, sizeof(probe.uniforms));
    // The surface shader tests alpha itself. Zero picks its variant without.
    state.lAlphaFail = DRAW_ALPHA_FAIL_NONE;
    fragment.AlphaTest[0] = b.properties[3][3] > 0 ? 6.0f : 0.0f;
    uint32 u = DrawListAddUniforms(list, &vertex, &fragment);
    const uint32 sampler = DRAW_SAMPLER_LINEAR_REPEAT;
    if (DrawListAddMesh(list, &state, scene.images[b.maps[0]].texture, sampler, u, fixAlpha, b.vb, b.ib, false, 0, b.indexCount, 0)) {
        SDL_GPUTexture *maps[] = { scene.images[b.maps[1]].texture, scene.images[b.maps[2]].texture,
            scene.images[b.maps[3]].texture, scene.images[probe.image].texture };
        uint32 samplers[] = { sampler, sampler, DRAW_SAMPLER_LINEAR_CLAMP, DRAW_SAMPLER_LINEAR_CLAMP };
        DrawListSetExtraTextures(list, 4, maps, samplers);
    }
}
