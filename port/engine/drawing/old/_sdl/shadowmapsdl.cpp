// Character shadows, as the PS2 version draws them (ZOldDrawPS2::DrawShadow:
// each caster rendered from its light into a 256 x 256 silhouette, projected
// onto the receivers) and as the PC version's options extend them (soft or
// hard edges, self-shadowing).
//
// The port does not redraw the receivers. Each caster goes into a tile of a
// float atlas holding, per texel, its nearest (colour, MIN blend) and farthest
// (alpha, MAX blend) depth along the light, relative to its centre. A
// full-screen pass per caster rebuilds each pixel's root position from the
// depth buffer, projects it into the light and shades it when it lies behind
// the whole caster (the drop shadow) or, with self-shadows on, behind the
// caster's own front surface. The passes take the largest value per pixel
// into a mask, and one pass multiplies the picture by it, as the PS2 merges
// its shadows through destination alpha.

#include "engine/drawing/old/_sdl/shadowmapsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
#include "engine/drawing/old/_sdl/staticprojectionsdl.h"
#include "engine/drawing/_sdl/pclightingsdl.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/drawing/zbonemodifybase.h"
#include "engine/geomsextend/zlnkobj.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zstdlib/zmath.h"

enum EShadowProgramSDL {
    SHADOW_CASTER = 0,
    SHADOW_MASK = 1,
    SHADOW_APPLY = 2,
    SHADOW_PROGRAM_COUNT = 3
};

enum {
    // ZOldDrawBase::HandleShadows draws at most eight pairs on PS2 (fifteen
    // while every position is forced) and up to sixteen with PC lighting.
    SHADOW_TILES_X = 4,
    SHADOW_TILES_Y = 4,
    SHADOW_TILES = SHADOW_TILES_X * SHADOW_TILES_Y,
    SHADOW_TILE_SIZE = 512,
    SHADOW_MAX_MESHES = 512,
    COLOR_WRITE_RGB = 0x7,
    COLOR_WRITE_ALL = 0xf
};

static const char *const s_apszPrograms[SHADOW_PROGRAM_COUNT] = { "shadowcaster", "shadowmask", "shadowapply" };

// Atlas texels with no caster: above EMPTY_DEPTH in shadowmap.hlsl.
static const float EMPTY_NEAR = 60000.0f;
static const float EMPTY_FAR = -60000.0f;
// An environment light is directional: the PS2 puts it 100000 units behind
// the caster; nearer keeps the float depths precise and is as parallel.
static const float DIRECTIONAL_DISTANCE = 3000.0f;
// Root units (Hitman is about 190 tall).
static const float MIN_CASTER_RADIUS = 60.0f;
static const float DEPTH_BIAS = 2.0f;
static const float SHADOW_LENGTH = 600.0f;
static const float DROP_STRENGTH = 0.5f;
static const float SELF_STRENGTH = 0.35f;
static const float SOFT_RADIUS_TEXELS = 2.5f;
// HandleShadows' distance fade: 700..1000 on PS2, 1700..2000 on PC (PC 0x4b465b).
static const float FADE_START = 700.0f;
static const float FADE_END = 1000.0f;
static const float PC_FADE_START = 1700.0f;
static const float PC_FADE_END = 2000.0f;

// Matches cbuffer CasterUniforms in shadowmap.hlsl.
struct SCasterUniformsSDL {
    float ObjectToLight[16];
    float CasterDepth[4];
};

// Matches cbuffer MaskUniforms in shadowmap.hlsl.
struct SMaskUniformsSDL {
    float ClipToRoot[16];
    float RootToLight[16];
    float Target[4];
    float Tile[4];
    float Light[4];
    float LightAxis[4];
    float Shadow[4];
    float Fade[4];
    float Camera[4];
    float AtlasSize[4];
    float Color[4];
};

struct SCasterMeshSDL {
    const void *pKey;
    float ObjectToRoot[16];
    uint32 lFirstIndex;
    uint32 lCount;
    uint32 lFirstVertex;
};

struct SShadowPassSDL {
    SDrawListSDL *pList;
    uint32 lTile;
    uint32 lFirstMesh;
    uint32 lNrMeshes;
    float RootToLight[16];
    float fCasterDepth;
    SMaskUniformsSDL Mask;
};

// A caster and light pair HandleShadows chose, waiting for the characters
// to be drawn.
struct SShadowRequestSDL {
    const ZBaseGeom *pLight;
    const ZBaseGeom *pCaster;
    const void *pKey;
};

struct SShadowGpuSDL {
    SGpuSDL *pGpu;
    SDL_GPUShader *apVertex[SHADOW_PROGRAM_COUNT];
    SDL_GPUShader *apFragment[SHADOW_PROGRAM_COUNT];
    SDL_GPUGraphicsPipeline *apPipelines[SHADOW_PROGRAM_COUNT];
    SDL_GPUTexture *pAtlas;
    SDL_GPUTexture *pMask;
    // A copy of the PC static shadows' buffer (ShadowMapKeepStaticShadows).
    SDL_GPUTexture *pStatic;
    SDL_GPUSampler *pPointSampler;
    bool bOpen;
    bool bFailed;
};

static SShadowGpuSDL s_Gpu;
static SCasterMeshSDL s_aMeshes[SHADOW_MAX_MESHES];
static uint32 s_lNrMeshes;
static SShadowPassSDL s_aPasses[SHADOW_TILES];
static uint32 s_lNrPasses;
static SShadowRequestSDL s_aRequests[SHADOW_TILES];
static uint32 s_lNrRequests;
static uint32 s_lFrame = 0xffffffff;
static bool s_bHaveCamera;
static float s_RootToClip[16];
static float s_StaticRootToClip[16];
static uint32 s_lStaticFrame = 0xffffffff;
static float s_CameraPosition[3];
static uint32 s_Viewport[4];
// The view's area the apply pass covers (ShadowMapFlush's).
static uint32 s_ApplyViewport[4];
static bool s_bRecordingSuspended;
// Passes for this frame not yet run (the first clears the atlas and mask).
static bool s_bAtlasCleared;
static bool s_bMaskCleared;

static void NewFrame(SDrawListSDL *pList)
{
    const uint32 lFrame = pList->pGpu->lFrame;
    if (lFrame == s_lFrame)
        return;
    s_lFrame = lFrame;
    s_lNrMeshes = 0;
    s_lNrPasses = 0;
    s_lNrRequests = 0;
    s_bHaveCamera = false;
}

static SDL_GPUGraphicsPipeline *CreatePipeline(SDL_GPUDevice *pDevice, uint32 lProgram, SDL_GPUTextureFormat Format)
{
    SDL_GPUColorTargetDescription Target;
    SDL_zero(Target);
    Target.format = Format;
    Target.blend_state.enable_blend = true;
    Target.blend_state.enable_color_write_mask = true;
    Target.blend_state.color_write_mask = lProgram == SHADOW_APPLY ? COLOR_WRITE_RGB : COLOR_WRITE_ALL;
    if (lProgram == SHADOW_CASTER) {
        Target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.color_blend_op = SDL_GPU_BLENDOP_MIN;
        Target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_MAX;
    } else if (lProgram == SHADOW_MASK) {
        Target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.color_blend_op = SDL_GPU_BLENDOP_MAX;
        Target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_MAX;
    } else {
        // Destination times source colour.
        Target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        Target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_COLOR;
        Target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        Target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        Target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    // The draw list's vertex layout (SDrawVertexSDL).
    SDL_GPUVertexBufferDescription Buffer;
    SDL_zero(Buffer);
    Buffer.pitch = sizeof(SDrawVertexSDL);
    Buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    SDL_GPUVertexAttribute Attributes[3];
    SDL_zero(Attributes);
    Attributes[0].location = 0;
    Attributes[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    Attributes[0].offset = 0;
    Attributes[1].location = 1;
    Attributes[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    Attributes[1].offset = 16;
    Attributes[2].location = 2;
    Attributes[2].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
    Attributes[2].offset = 24;
    SDL_GPUGraphicsPipelineCreateInfo Info;
    SDL_zero(Info);
    Info.vertex_shader = s_Gpu.apVertex[lProgram];
    Info.fragment_shader = s_Gpu.apFragment[lProgram];
    if (lProgram == SHADOW_CASTER) {
        Info.vertex_input_state.vertex_buffer_descriptions = &Buffer;
        Info.vertex_input_state.num_vertex_buffers = 1;
        Info.vertex_input_state.vertex_attributes = Attributes;
        Info.vertex_input_state.num_vertex_attributes = 3;
    }
    Info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    Info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    Info.target_info.color_target_descriptions = &Target;
    Info.target_info.num_color_targets = 1;
    return SDL_CreateGPUGraphicsPipeline(pDevice, &Info);
}

static SDL_GPUTexture *CreateTexture(SDL_GPUDevice *pDevice, SDL_GPUTextureFormat Format, uint32 lWidth, uint32 lHeight)
{
    SDL_GPUTextureCreateInfo Info;
    SDL_zero(Info);
    Info.type = SDL_GPU_TEXTURETYPE_2D;
    Info.format = Format;
    Info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    Info.width = lWidth;
    Info.height = lHeight;
    Info.layer_count_or_depth = 1;
    Info.num_levels = 1;
    return SDL_CreateGPUTexture(pDevice, &Info);
}

void ShadowMapClose(SDL_GPUDevice *pDevice)
{
    if (!pDevice)
        return;
    for (uint32 i = 0; i != SHADOW_PROGRAM_COUNT; i++) {
        if (s_Gpu.apPipelines[i])
            SDL_ReleaseGPUGraphicsPipeline(pDevice, s_Gpu.apPipelines[i]);
        if (s_Gpu.apVertex[i])
            SDL_ReleaseGPUShader(pDevice, s_Gpu.apVertex[i]);
        if (s_Gpu.apFragment[i])
            SDL_ReleaseGPUShader(pDevice, s_Gpu.apFragment[i]);
    }
    if (s_Gpu.pAtlas)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pAtlas);
    if (s_Gpu.pMask)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pMask);
    if (s_Gpu.pStatic)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pStatic);
    if (s_Gpu.pPointSampler)
        SDL_ReleaseGPUSampler(pDevice, s_Gpu.pPointSampler);
    SDL_zero(s_Gpu);
}

static bool ShadowOpen(SGpuSDL *pGpu)
{
    if (s_Gpu.bOpen || s_Gpu.bFailed)
        return s_Gpu.bOpen;
    s_Gpu.bFailed = true;
    if (!pGpu || !pGpu->pDevice || !pGpu->bDepthSampler)
        return false;
    SDL_GPUDevice *pDevice = pGpu->pDevice;
    s_Gpu.pGpu = pGpu;
    const SDL_GPUTextureFormat AtlasFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    bool bReady = SDL_GPUTextureSupportsFormat(pDevice, AtlasFormat, SDL_GPU_TEXTURETYPE_2D,
        SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    for (uint32 i = 0; bReady && i != SHADOW_PROGRAM_COUNT; i++) {
        const SShaderBlobSDL *pBlob = ShaderBlobSDL(s_apszPrograms[i]);
        if (!pBlob) {
            bReady = false;
            break;
        }
        s_Gpu.apVertex[i] = ShaderCreateSDL(pDevice, pBlob, SDL_GPU_SHADERSTAGE_VERTEX);
        s_Gpu.apFragment[i] = ShaderCreateSDL(pDevice, pBlob, SDL_GPU_SHADERSTAGE_FRAGMENT);
        bReady = s_Gpu.apVertex[i] && s_Gpu.apFragment[i];
        if (bReady) {
            s_Gpu.apPipelines[i] = CreatePipeline(pDevice, i, i == SHADOW_CASTER ? AtlasFormat : pGpu->ColorFormat);
            bReady = s_Gpu.apPipelines[i] != 0;
        }
    }
    if (bReady) {
        s_Gpu.pAtlas = CreateTexture(pDevice, AtlasFormat, SHADOW_TILES_X * SHADOW_TILE_SIZE, SHADOW_TILES_Y * SHADOW_TILE_SIZE);
        s_Gpu.pMask = CreateTexture(pDevice, pGpu->ColorFormat, GpuView().lWidth, GpuView().lHeight);
        s_Gpu.pStatic = CreateTexture(pDevice, pGpu->ColorFormat, GpuView().lWidth, GpuView().lHeight);
        bReady = s_Gpu.pAtlas && s_Gpu.pMask && s_Gpu.pStatic;
    }
    if (bReady) {
        SDL_GPUSamplerCreateInfo Info;
        SDL_zero(Info);
        Info.min_filter = SDL_GPU_FILTER_NEAREST;
        Info.mag_filter = SDL_GPU_FILTER_NEAREST;
        Info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        Info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        Info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        Info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        s_Gpu.pPointSampler = SDL_CreateGPUSampler(pDevice, &Info);
        bReady = s_Gpu.pPointSampler != 0;
    }
    if (!bReady) {
        SDL_Log("character shadows: %s", SDL_GetError());
        ShadowMapClose(pDevice);
        s_Gpu.bFailed = true;
        return false;
    }
    s_Gpu.bOpen = true;
    return true;
}

// Row-vector 4 x 4 inverse in double precision: root coordinates run to a few
// thousand units and the shadow test needs better than one.
static bool Invert44(float *pOut, const float *pIn)
{
    double A[4][8];
    for (uint32 r = 0; r != 4; r++) {
        for (uint32 c = 0; c != 4; c++) {
            A[r][c] = pIn[r * 4 + c];
            A[r][c + 4] = r == c ? 1.0 : 0.0;
        }
    }
    for (uint32 c = 0; c != 4; c++) {
        uint32 lPivot = c;
        for (uint32 r = c + 1; r != 4; r++) {
            if (SDL_fabs(A[r][c]) > SDL_fabs(A[lPivot][c]))
                lPivot = r;
        }
        if (SDL_fabs(A[lPivot][c]) < 1e-30)
            return false;
        for (uint32 k = 0; k != 8; k++) {
            double t = A[c][k];
            A[c][k] = A[lPivot][k];
            A[lPivot][k] = t;
        }
        double fScale = 1.0 / A[c][c];
        for (uint32 k = 0; k != 8; k++)
            A[c][k] *= fScale;
        for (uint32 r = 0; r != 4; r++) {
            if (r == c)
                continue;
            double fFactor = A[r][c];
            for (uint32 k = 0; k != 8; k++)
                A[r][k] -= fFactor * A[c][k];
        }
    }
    for (uint32 r = 0; r != 4; r++) {
        for (uint32 c = 0; c != 4; c++)
            pOut[r * 4 + c] = static_cast<float>(A[r][c + 4]);
    }
    return true;
}

void ShadowMapRecordMesh(SDrawListSDL *pList, const void *pKey, const float *pObjectToRoot44, uint32 lFirstIndex, uint32 lCount,
    uint32 lFirstVertex, const float *pRootToClip, const float *pCameraPosition, const uint32 *pViewport)
{
    if (Settings().lShadowDetail == SHADOW_DETAIL_NONE || !pKey || !lCount || s_bRecordingSuspended)
        return;
    NewFrame(pList);
    if (!s_bHaveCamera) {
        s_bHaveCamera = true;
        SDL_memcpy(s_RootToClip, pRootToClip, sizeof(s_RootToClip));
        SDL_memcpy(s_CameraPosition, pCameraPosition, sizeof(s_CameraPosition));
        SDL_memcpy(s_Viewport, pViewport, sizeof(s_Viewport));
    } else if (SDL_memcmp(s_RootToClip, pRootToClip, sizeof(s_RootToClip)) != 0) {
        // Another view's camera (the picture-in-picture): its characters cast
        // no shadows there.
        return;
    }
    if (s_lNrMeshes == SHADOW_MAX_MESHES)
        return;
    SCasterMeshSDL *pMesh = &s_aMeshes[s_lNrMeshes++];
    pMesh->pKey = pKey;
    SDL_memcpy(pMesh->ObjectToRoot, pObjectToRoot44, sizeof(pMesh->ObjectToRoot));
    pMesh->lFirstIndex = lFirstIndex;
    pMesh->lCount = lCount;
    pMesh->lFirstVertex = lFirstVertex;
}

static void RunKeepStatic(void *pData, SDL_GPUCommandBuffer *pCommands)
{
    (void)pData;
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCommands);
    if (!pCopy)
        return;
    SDL_GPUTextureLocation Source;
    SDL_zero(Source);
    Source.texture = s_Gpu.pGpu->pTempTarget;
    SDL_GPUTextureLocation Destination;
    SDL_zero(Destination);
    Destination.texture = s_Gpu.pStatic;
    SDL_CopyGPUTextureToTexture(pCopy, &Source, &Destination, GpuView().lWidth, GpuView().lHeight, 1, false);
    SDL_EndGPUCopyPass(pCopy);
}

void ShadowMapKeepStaticShadows(SDrawListSDL *pList, const float *pRootToClip)
{
    if (Settings().lShadowDetail == SHADOW_DETAIL_NONE || !PcLightingActive() || !ShadowOpen(pList->pGpu))
        return;
    s_lStaticFrame = pList->pGpu->lFrame;
    SDL_memcpy(s_StaticRootToClip, pRootToClip, sizeof(s_StaticRootToClip));
    DrawListAddPass(pList, RunKeepStatic, 0, pList->pGpu->pColorTarget, false);
}

void ShadowMapSuspendRecording(bool bSuspend)
{
    s_bRecordingSuspended = bSuspend;
}

static void Normalize(float *v)
{
    float fLength = SDL_sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (fLength > 0.0f) {
        v[0] /= fLength;
        v[1] /= fLength;
        v[2] /= fLength;
    }
}

static float Dot(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void Cross(float *pOut, const float *a, const float *b)
{
    pOut[0] = a[1] * b[2] - a[2] * b[1];
    pOut[1] = a[2] * b[0] - a[0] * b[2];
    pOut[2] = a[0] * b[1] - a[1] * b[0];
}

static void RunShadow(void *pData, SDL_GPUCommandBuffer *pCommands)
{
    const SShadowPassSDL *pPass = static_cast<const SShadowPassSDL *>(pData);
    SDrawListSDL *pList = pPass->pList;
    // The caster's tile.
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = s_Gpu.pAtlas;
    Color.load_op = s_bAtlasCleared ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    Color.clear_color.r = EMPTY_NEAR;
    Color.clear_color.g = EMPTY_NEAR;
    Color.clear_color.b = EMPTY_NEAR;
    Color.clear_color.a = EMPTY_FAR;
    s_bAtlasCleared = true;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return;
    SDL_GPUViewport Viewport;
    SDL_zero(Viewport);
    Viewport.x = static_cast<float>((pPass->lTile % SHADOW_TILES_X) * SHADOW_TILE_SIZE);
    Viewport.y = static_cast<float>((pPass->lTile / SHADOW_TILES_X) * SHADOW_TILE_SIZE);
    Viewport.w = static_cast<float>(SHADOW_TILE_SIZE);
    Viewport.h = static_cast<float>(SHADOW_TILE_SIZE);
    Viewport.max_depth = 1.0f;
    SDL_SetGPUViewport(pRenderPass, &Viewport);
    SDL_Rect Scissor;
    Scissor.x = static_cast<int>(Viewport.x);
    Scissor.y = static_cast<int>(Viewport.y);
    Scissor.w = SHADOW_TILE_SIZE;
    Scissor.h = SHADOW_TILE_SIZE;
    SDL_SetGPUScissor(pRenderPass, &Scissor);
    SDL_BindGPUGraphicsPipeline(pRenderPass, s_Gpu.apPipelines[SHADOW_CASTER]);
    SDL_GPUBufferBinding Vertices;
    Vertices.buffer = pList->pVertexBuffer;
    Vertices.offset = 0;
    SDL_BindGPUVertexBuffers(pRenderPass, 0, &Vertices, 1);
    SDL_GPUBufferBinding Indices;
    Indices.buffer = pList->pIndexBuffer;
    Indices.offset = 0;
    SDL_BindGPUIndexBuffer(pRenderPass, &Indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    for (uint32 m = 0; m != pPass->lNrMeshes; m++) {
        const SCasterMeshSDL *pMesh = &s_aMeshes[pPass->lFirstMesh + m];
        SCasterUniformsSDL Uniforms;
        SDL_zero(Uniforms);
        mmmul44(Uniforms.ObjectToLight, pMesh->ObjectToRoot, pPass->RootToLight);
        Uniforms.CasterDepth[0] = pPass->fCasterDepth;
        SDL_PushGPUVertexUniformData(pCommands, 0, &Uniforms, sizeof(Uniforms));
        SDL_DrawGPUIndexedPrimitives(pRenderPass, pMesh->lCount, 1, pMesh->lFirstIndex, static_cast<Sint32>(pMesh->lFirstVertex), 0);
    }
    SDL_EndGPURenderPass(pRenderPass);
    // Its shadow, into the mask.
    SDL_zero(Color);
    Color.texture = s_Gpu.pMask;
    Color.load_op = s_bMaskCleared ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    s_bMaskCleared = true;
    pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return;
    GpuScissorRect(static_cast<int32>(s_Viewport[0]), static_cast<int32>(s_Viewport[1]), static_cast<int32>(s_Viewport[2]),
        static_cast<int32>(s_Viewport[3]), true, &Scissor);
    SDL_SetGPUScissor(pRenderPass, &Scissor);
    SDL_BindGPUGraphicsPipeline(pRenderPass, s_Gpu.apPipelines[SHADOW_MASK]);
    SDL_PushGPUFragmentUniformData(pCommands, 0, &pPass->Mask, sizeof(pPass->Mask));
    SDL_GPUTextureSamplerBinding Samplers[3];
    Samplers[0].texture = s_Gpu.pGpu->pDepthTarget;
    Samplers[0].sampler = s_Gpu.pPointSampler;
    Samplers[1].texture = s_Gpu.pAtlas;
    Samplers[1].sampler = s_Gpu.pPointSampler;
    Samplers[2].texture = s_Gpu.pStatic;
    Samplers[2].sampler = s_Gpu.pPointSampler;
    SDL_BindGPUFragmentSamplers(pRenderPass, 0, Samplers, 3);
    SDL_DrawGPUPrimitives(pRenderPass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pRenderPass);
}

void ShadowMapDraw(SDrawListSDL *pList, const ZBaseGeom *pLight, const ZBaseGeom *pCaster, const void *pCasterKey)
{
    if (Settings().lShadowDetail == SHADOW_DETAIL_NONE || !pLight || !pCaster || !pCasterKey)
        return;
    NewFrame(pList);
    if (s_lNrRequests == SHADOW_TILES)
        return;
    SShadowRequestSDL *pRequest = &s_aRequests[s_lNrRequests++];
    pRequest->pLight = pLight;
    pRequest->pCaster = pCaster;
    pRequest->pKey = pCasterKey;
}

// One pair: the caster's tile and its shadow in the mask.
static void DrawPair(SDrawListSDL *pList, const ZBaseGeom *pLight, const ZBaseGeom *pCaster, const void *pCasterKey)
{
    if (s_lNrPasses == SHADOW_TILES)
        return;
    if (s_lNrPasses == 0) {
        s_bAtlasCleared = false;
        s_bMaskCleared = false;
    }
    if (!s_bHaveCamera)
        return;
    // The caster's meshes this frame, gathered into one run.
    uint32 lFirst = s_lNrMeshes;
    uint32 lCount = 0;
    for (uint32 i = 0; i != lFirst && s_lNrMeshes + lCount < SHADOW_MAX_MESHES; i++) {
        if (s_aMeshes[i].pKey != pCasterKey)
            continue;
        s_aMeshes[lFirst + lCount] = s_aMeshes[i];
        lCount++;
    }
    if (!lCount)
        return;
    // Fade with the caster's distance from the camera, as HandleShadows ranks
    // the pairs.
    const bool bPcLighting = PcLightingActive();
    ZLNKOBJ *pLnkObj = static_cast<ZLNKOBJ *>(pCaster->GetGeom());
    float fCameraFade = 1.0f;
    if (pLnkObj && pLnkObj->GetBoneModifier()) {
        const float fDistance = pLnkObj->GetBoneModifier()->GetDistanceFromCamera();
        const float fStart = bPcLighting ? PC_FADE_START : FADE_START;
        const float fEnd = bPcLighting ? PC_FADE_END : FADE_END;
        fCameraFade = SDL_clamp((fEnd - fDistance) / (fEnd - fStart), 0.0f, 1.0f);
    }
    if (fCameraFade <= 0.0f)
        return;
    // The caster's bounds and the light.
    float m0[9];
    float p0[3];
    pCaster->GetRootTM(m0, p0);
    float vCentre[3];
    const float *pCen = pCaster->Cen();
    for (uint32 c = 0; c != 3; c++)
        vCentre[c] = p0[c] + pCen[0] * m0[c] + pCen[1] * m0[3 + c] + pCen[2] * m0[6 + c];
    const float *pSize = pCaster->Size();
    float fRadius = SDL_sqrtf(pSize[0] * pSize[0] + pSize[1] * pSize[1] + pSize[2] * pSize[2]);
    fRadius = fRadius > MIN_CASTER_RADIUS ? fRadius : MIN_CASTER_RADIUS;
    float mLight[9];
    float vLight[3];
    pLight->GetRootTM(mLight, vLight);
    const SPrimLightOmni *pPrimLight = static_cast<const SPrimLightOmni *>(ResolvePrim(pLight->GetPrimHandle()));
    if (!pPrimLight)
        return;
    const uint32 lType = pPrimLight->lLightType;
    const bool bDirectional = lType == LIGHTTYPE_ENVIRONMENT || lType == LIGHTTYPE_ENVIRONMENT_DIRECTIONAL;
    if (bDirectional) {
        for (uint32 c = 0; c != 3; c++)
            vLight[c] = vCentre[c] - DIRECTIONAL_DISTANCE * mLight[c];
    }
    float vAxis[3] = { vCentre[0] - vLight[0], vCentre[1] - vLight[1], vCentre[2] - vLight[2] };
    const float fDistance = SDL_sqrtf(Dot(vAxis, vAxis));
    if (fDistance < fRadius * 1.1f)
        return;
    Normalize(vAxis);
    float vUp[3] = { 0.0f, 1.0f, 0.0f };
    if (SDL_fabsf(vAxis[1]) > 0.99f) {
        vUp[0] = 1.0f;
        vUp[1] = 0.0f;
    }
    float vSide[3];
    Cross(vSide, vAxis, vUp);
    Normalize(vSide);
    float vUp2[3];
    Cross(vUp2, vSide, vAxis);
    const float fTan = fRadius / SDL_sqrtf(fDistance * fDistance - fRadius * fRadius);
    SShadowPassSDL *pPass = &s_aPasses[s_lNrPasses];
    SDL_zerop(pPass);
    pPass->pList = pList;
    pPass->lTile = s_lNrPasses;
    pPass->lFirstMesh = lFirst;
    pPass->lNrMeshes = lCount;
    pPass->fCasterDepth = fDistance;
    // Root to the light's clip space: x and y over the caster's cone, z half
    // the distance (inside the depth range), w the distance along the axis.
    float *M = pPass->RootToLight;
    for (uint32 r = 0; r != 3; r++) {
        M[r * 4 + 0] = vSide[r] / fTan;
        M[r * 4 + 1] = vUp2[r] / fTan;
        M[r * 4 + 2] = 0.5f * vAxis[r];
        M[r * 4 + 3] = vAxis[r];
    }
    M[12] = -Dot(vLight, vSide) / fTan;
    M[13] = -Dot(vLight, vUp2) / fTan;
    M[14] = -0.5f * Dot(vLight, vAxis);
    M[15] = -Dot(vLight, vAxis);
    SMaskUniformsSDL *pMask = &pPass->Mask;
    if (!Invert44(pMask->ClipToRoot, s_RootToClip))
        return;
    SDL_memcpy(pMask->RootToLight, M, sizeof(pMask->RootToLight));
    const SGpuViewSDL &View = GpuView();
    pMask->Target[0] = static_cast<float>(View.lWidth);
    pMask->Target[1] = static_cast<float>(View.lHeight);
    pMask->Target[2] = 1.0f / static_cast<float>(View.lWidth);
    pMask->Target[3] = 1.0f / static_cast<float>(View.lHeight);
    const float fAtlasWidth = static_cast<float>(SHADOW_TILES_X * SHADOW_TILE_SIZE);
    const float fAtlasHeight = static_cast<float>(SHADOW_TILES_Y * SHADOW_TILE_SIZE);
    pMask->Tile[0] = static_cast<float>((pPass->lTile % SHADOW_TILES_X) * SHADOW_TILE_SIZE) / fAtlasWidth;
    pMask->Tile[1] = static_cast<float>((pPass->lTile / SHADOW_TILES_X) * SHADOW_TILE_SIZE) / fAtlasHeight;
    pMask->Tile[2] = static_cast<float>(SHADOW_TILE_SIZE) / fAtlasWidth;
    pMask->Tile[3] = static_cast<float>(SHADOW_TILE_SIZE) / fAtlasHeight;
    for (uint32 c = 0; c != 3; c++) {
        pMask->Light[c] = vLight[c];
        pMask->LightAxis[c] = vAxis[c];
        pMask->Camera[c] = s_CameraPosition[c];
    }
    pMask->Light[3] = bDirectional ? 1.0f : 0.0f;
    pMask->LightAxis[3] = fDistance;
    // With pc_lighting the PC's drop shadow: the light record's static shadow
    // colour is the light left in the shadow (PC 0x4b5672 packs it as
    // g_vDropShadowColor with the alpha min(4.24 x strength, 255), which is
    // 255 for 47 and for a strong pair; ShadowDrop_VS20 in Standard20.fx
    // takes (1 - colour) x alpha), where the PS2's shadows are a grey half.
    float fStrength = DROP_STRENGTH;
    pMask->Color[0] = 1.0f;
    pMask->Color[1] = 1.0f;
    pMask->Color[2] = 1.0f;
    pMask->Color[3] = 0.0f;
    if (PcLightingActive()) {
        pMask->Color[3] = s_lStaticFrame == pList->pGpu->lFrame && SDL_memcmp(s_StaticRootToClip, s_RootToClip, sizeof(s_RootToClip)) == 0 ? 1.0f : 0.0f;
        const uint32 lColor = pPrimLight->lStaticShadowColor;
        fStrength = 1.0f;
        pMask->Color[0] = 1.0f - static_cast<float>((lColor >> 16) & 0xff) / 255.0f;
        pMask->Color[1] = 1.0f - static_cast<float>((lColor >> 8) & 0xff) / 255.0f;
        pMask->Color[2] = 1.0f - static_cast<float>(lColor & 0xff) / 255.0f;
    }
    pMask->Shadow[0] = fStrength * fCameraFade;
    pMask->Shadow[1] = DEPTH_BIAS;
    pMask->Shadow[2] = Settings().bSoftShadows ? SOFT_RADIUS_TEXELS : 0.0f;
    pMask->Shadow[3] = Settings().bSelfShadows ? SELF_STRENGTH / fStrength : 0.0f;
    if (!bDirectional && lType < LIGHTTYPE_ENVIRONMENT && pPrimLight->fFarRange > pPrimLight->fNearRange) {
        pMask->Fade[0] = pPrimLight->fNearRange;
        pMask->Fade[1] = pPrimLight->fFarRange;
    }
    // PC's ShadowDrop_VS20 does not fade drop shadows by distance behind the
    // caster (only by the light's NearRange..FarRange above).
    pMask->Fade[2] = bPcLighting ? 0.0f : SHADOW_LENGTH;
    pMask->Fade[3] = fRadius;
    pMask->AtlasSize[0] = 1.0f / fAtlasWidth;
    pMask->AtlasSize[1] = 1.0f / fAtlasHeight;
    s_lNrMeshes += lCount;
    s_lNrPasses++;
    DrawListAddPass(pList, RunShadow, pPass, pList->pGpu->pColorTarget, false);
}

static void RunApply(void *pData, SDL_GPUCommandBuffer *pCommands)
{
    (void)pData;
    if (!s_bMaskCleared)
        return;
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = s_Gpu.pGpu->pColorTarget;
    Color.load_op = SDL_GPU_LOADOP_LOAD;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return;
    SDL_Rect Scissor;
    GpuScissorRect(static_cast<int32>(s_ApplyViewport[0]), static_cast<int32>(s_ApplyViewport[1]), static_cast<int32>(s_ApplyViewport[2]),
        static_cast<int32>(s_ApplyViewport[3]), true, &Scissor);
    SDL_SetGPUScissor(pRenderPass, &Scissor);
    SDL_BindGPUGraphicsPipeline(pRenderPass, s_Gpu.apPipelines[SHADOW_APPLY]);
    SDL_GPUTextureSamplerBinding Sampler;
    Sampler.texture = s_Gpu.pMask;
    Sampler.sampler = s_Gpu.pPointSampler;
    SDL_BindGPUFragmentSamplers(pRenderPass, 0, &Sampler, 1);
    SDL_DrawGPUPrimitives(pRenderPass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pRenderPass);
}

SDL_GPURenderPass *ShadowMapBeginMask(SDL_GPUCommandBuffer *pCommands, const uint32 *pViewport)
{
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = s_Gpu.pMask;
    Color.load_op = s_bMaskCleared ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    s_bMaskCleared = true;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return 0;
    SDL_Rect Scissor;
    GpuScissorRect(static_cast<int32>(pViewport[0]), static_cast<int32>(pViewport[1]), static_cast<int32>(pViewport[2]),
        static_cast<int32>(pViewport[3]), true, &Scissor);
    SDL_SetGPUScissor(pRenderPass, &Scissor);
    return pRenderPass;
}

void ShadowMapFlush(SDrawListSDL *pList, const float *pRootToClip, const uint32 *pViewport)
{
    const bool bPairs = s_lFrame == pList->pGpu->lFrame && s_lNrRequests && s_bHaveCamera && SDL_memcmp(pRootToClip, s_RootToClip, sizeof(s_RootToClip)) == 0;
    // The PC's projected static shadows on characters go into the same mask
    // (staticprojectionsdl.cpp), as the PC draws them into its shadow buffer.
    const bool bProjections = StaticProjectionPending(pList, pRootToClip);
    if ((!bPairs && !bProjections) || !ShadowOpen(pList->pGpu))
        return;
    NewFrame(pList);
    if (s_lNrPasses == 0) {
        s_bAtlasCleared = false;
        s_bMaskCleared = false;
    }
    if (bPairs) {
        for (uint32 i = 0; i != s_lNrRequests; i++)
            DrawPair(pList, s_aRequests[i].pLight, s_aRequests[i].pCaster, s_aRequests[i].pKey);
    }
    s_lNrRequests = 0;
    const bool bProjected = bProjections && StaticProjectionFlush(pList, pRootToClip);
    SDL_memcpy(s_ApplyViewport, pViewport, sizeof(s_ApplyViewport));
    if (s_lNrPasses || bProjected)
        DrawListAddPass(pList, RunApply, 0, pList->pGpu->pColorTarget, false);
}
